#!/usr/bin/env python3
"""
Заполнение CoworkDesk тестовыми бронированиями.

Создаёт синтетических пользователей и брони с разной загрузкой:
  - будни: утренний и дневной пик (высокая заполняемость)
  - выходные: умеренная загрузка
  - часть броней отменена (status = cancelled)

Использование:
  pip install -r scripts/requirements.txt
  python scripts/seed_bookings.py
  python scripts/seed_bookings.py --fill-rate 0.9 --days 45 --users 80
  python scripts/seed_bookings.py --clear   # удалить только синтетические брони/пользователей
"""

from __future__ import annotations

import argparse
import os
import random
import sys
from dataclasses import dataclass
from datetime import date, datetime, time, timedelta
from typing import Dict, List, Tuple

try:
    import psycopg2
    from psycopg2.extras import execute_batch
except ImportError:
    print("Установите зависимости: pip install -r scripts/requirements.txt", file=sys.stderr)
    sys.exit(1)

# Тот же хеш, что у ivan@example.com / user123 (см. sql/seed.sql)
USER_PASSWORD_HASH = (
    "$sha256$b2c3d4e5f60718293a4b5c6d7e8f901a2$"
    "ea72e304c643d38541dfe825aa8f553cb771c52dd98776bfa8f0343138a74fb2"
)

SYNTH_EMAIL_PREFIX = "synth_user_"
SYNTH_EMAIL_DOMAIN = "@loadtest.coworkdesk.local"


@dataclass
class Desk:
    id: int
    zone_id: int
    code: str


@dataclass
class Interval:
    start: datetime
    end: datetime

    def overlaps(self, other: "Interval") -> bool:
        return self.start < other.end and other.start < self.end


def db_connect():
    dsn = os.environ.get(
        "COWORKDESK_DB",
        "host=localhost port=5432 dbname=coworkdesk user=coworker password=coworkpass",
    )
    # libpq-строка → kwargs для psycopg2
    parts: Dict[str, str] = {}
    for token in dsn.split():
        if "=" in token:
            k, v = token.split("=", 1)
            parts[k] = v
    return psycopg2.connect(
        host=parts.get("host", "localhost"),
        port=int(parts.get("port", 5432)),
        dbname=parts.get("dbname", "coworkdesk"),
        user=parts.get("user", "coworker"),
        password=parts.get("password", "coworkpass"),
    )


def clear_synthetic(conn) -> None:
    with conn.cursor() as cur:
        cur.execute(
            "DELETE FROM bookings WHERE user_id IN ("
            "  SELECT id FROM users WHERE email LIKE %s"
            ")",
            (f"{SYNTH_EMAIL_PREFIX}%{SYNTH_EMAIL_DOMAIN}",),
        )
        cur.execute(
            "DELETE FROM users WHERE email LIKE %s",
            (f"{SYNTH_EMAIL_PREFIX}%{SYNTH_EMAIL_DOMAIN}",),
        )
    conn.commit()
    print("Удалены синтетические пользователи и их брони.")


def ensure_users(conn, count: int) -> List[int]:
    rows = []
    for i in range(1, count + 1):
        email = f"{SYNTH_EMAIL_PREFIX}{i:04d}{SYNTH_EMAIL_DOMAIN}"
        name = f"Тестовый пользователь {i}"
        rows.append((email, name, USER_PASSWORD_HASH))

    with conn.cursor() as cur:
        execute_batch(
            cur,
            """
            INSERT INTO users(email, name, password_hash)
            VALUES (%s, %s, %s)
            ON CONFLICT (email) DO UPDATE SET name = EXCLUDED.name
            RETURNING id
            """,
            rows,
            page_size=200,
        )
        # Перечитать id (execute_batch с RETURNING ненадёжен)
        cur.execute(
            "SELECT id FROM users WHERE email LIKE %s ORDER BY id",
            (f"{SYNTH_EMAIL_PREFIX}%{SYNTH_EMAIL_DOMAIN}",),
        )
        ids = [r[0] for r in cur.fetchall()]
    conn.commit()
    print(f"Пользователей для нагрузочных тестов: {len(ids)}")
    return ids


def load_desks(conn) -> List[Desk]:
    with conn.cursor() as cur:
        cur.execute(
            "SELECT id, zone_id, code FROM desks WHERE is_active = TRUE ORDER BY zone_id, id"
        )
        return [Desk(*row) for row in cur.fetchall()]


def peak_fill_rate(weekday: int, weekend_rate: float, weekday_rate: float) -> float:
    # weekday: 0=пн .. 6=вс
    if weekday >= 5:
        return weekend_rate
    return weekday_rate


def generate_slots(day: date) -> List[Tuple[time, time, str]]:
    """Слоты дня: (начало, конец, метка периода)."""
    return [
        (time(8, 0), time(10, 0), "morning"),
        (time(10, 0), time(13, 0), "peak_am"),
        (time(13, 0), time(14, 0), "lunch"),
        (time(14, 0), time(18, 0), "peak_pm"),
        (time(18, 0), time(21, 0), "evening"),
    ]


def pick_duration_hours(rng: random.Random) -> int:
    return rng.choice([2, 3, 4, 5, 8])


def try_book_desk(
    desk_id: int,
    start: datetime,
    end: datetime,
    schedule: Dict[int, List[Interval]],
) -> bool:
    slot = Interval(start, end)
    for existing in schedule.setdefault(desk_id, []):
        if slot.overlaps(existing):
            return False
    schedule[desk_id].append(slot)
    return True


def generate_bookings(
    desks: List[Desk],
    user_ids: List[int],
    days_back: int,
    days_forward: int,
    weekday_fill: float,
    weekend_fill: float,
    cancel_ratio: float,
    seed: int,
) -> List[Tuple[int, int, datetime, datetime, str]]:
    rng = random.Random(seed)
    schedule: Dict[int, List[Interval]] = {}
    bookings: List[Tuple[int, int, datetime, datetime, str]] = []

    today = date.today()
    start_day = today - timedelta(days=days_back)
    end_day = today + timedelta(days=days_forward)

    desks_by_zone: Dict[int, List[Desk]] = {}
    for d in desks:
        desks_by_zone.setdefault(d.zone_id, []).append(d)

    cur = start_day
    while cur <= end_day:
        fill = peak_fill_rate(cur.weekday(), weekend_fill, weekday_fill)
        for t_start, t_end, period in generate_slots(cur):
            # В обед загрузка ниже
            slot_fill = fill * (0.45 if period == "lunch" else 1.0)
            if period == "evening":
                slot_fill *= 0.6

            for zone_id, zone_desks in desks_by_zone.items():
                target = int(len(zone_desks) * slot_fill)
                if target <= 0:
                    continue
                chosen = rng.sample(zone_desks, min(target, len(zone_desks)))

                for desk in chosen:
                    # Иногда бронь короче слота
                    if rng.random() < 0.25:
                        hours = pick_duration_hours(rng)
                        start_dt = datetime.combine(cur, t_start)
                        end_dt = start_dt + timedelta(hours=hours)
                        if end_dt.time() > t_end:
                            end_dt = datetime.combine(cur, t_end)
                    else:
                        start_dt = datetime.combine(cur, t_start)
                        end_dt = datetime.combine(cur, t_end)

                    if end_dt <= start_dt:
                        continue
                    if not try_book_desk(desk.id, start_dt, end_dt, schedule):
                        continue

                    user_id = rng.choice(user_ids)
                    status = "cancelled" if rng.random() < cancel_ratio else "active"
                    bookings.append((user_id, desk.id, start_dt, end_dt, status))

        cur += timedelta(days=1)

    return bookings


def insert_bookings(conn, bookings: List[Tuple], batch_size: int = 500) -> int:
    sql = """
        INSERT INTO bookings(user_id, desk_id, start_time, end_time, status)
        VALUES (%s, %s, %s, %s, %s)
    """
    inserted = 0
    with conn.cursor() as cur:
        for i in range(0, len(bookings), batch_size):
            chunk = bookings[i : i + batch_size]
            try:
                execute_batch(cur, sql, chunk, page_size=batch_size)
                inserted += len(chunk)
            except psycopg2.Error as e:
                conn.rollback()
                # Поштучно при редких конфликтах EXCLUDE
                for row in chunk:
                    try:
                        cur.execute(sql, row)
                        inserted += 1
                    except psycopg2.Error:
                        conn.rollback()
                conn.commit()
            else:
                conn.commit()
    return inserted


def print_stats(conn) -> None:
    with conn.cursor() as cur:
        cur.execute("SELECT COUNT(*) FROM bookings WHERE status = 'active'")
        active = cur.fetchone()[0]
        cur.execute("SELECT COUNT(*) FROM bookings WHERE status = 'cancelled'")
        cancelled = cur.fetchone()[0]
        cur.execute("SELECT COUNT(*) FROM desks WHERE is_active")
        desks = cur.fetchone()[0]

        cur.execute(
            """
            SELECT z.name,
                   COUNT(DISTINCT b.desk_id) FILTER (WHERE b.status = 'active'),
                   COUNT(DISTINCT d.id)
            FROM zones z
            LEFT JOIN desks d ON d.zone_id = z.id AND d.is_active
            LEFT JOIN bookings b ON b.desk_id = d.id
                AND b.status = 'active'
                AND b.start_time <= now() + interval '14 days'
                AND b.end_time >= now() - interval '14 days'
            GROUP BY z.id, z.name
            ORDER BY z.id
            """
        )
        zones = cur.fetchall()

    print("\n--- Статистика БД ---")
    print(f"Активных броней:    {active}")
    print(f"Отменённых броней:  {cancelled}")
    print(f"Рабочих мест:       {desks}")
    print("Загрузка по зонам (±14 дней от сегодня, уникальные места с бронью):")
    for name, booked, total in zones:
        pct = 100.0 * booked / total if total else 0
        print(f"  {name:16} {booked:4}/{total:<4} ({pct:.1f}%)")


def main() -> None:
    parser = argparse.ArgumentParser(description="Заполнение CoworkDesk тестовыми бронями")
    parser.add_argument("--users", type=int, default=60, help="число синтетических пользователей")
    parser.add_argument("--days-back", type=int, default=30, help="дней истории назад")
    parser.add_argument("--days-forward", type=int, default=30, help="дней вперёд")
    parser.add_argument("--fill-rate", type=float, default=0.75, help="заполняемость в будни (0..1)")
    parser.add_argument("--weekend-rate", type=float, default=0.35, help="заполняемость в выходные")
    parser.add_argument("--cancel-ratio", type=float, default=0.08, help="доля отменённых броней")
    parser.add_argument("--seed", type=int, default=42)
    parser.add_argument("--clear", action="store_true", help="удалить синтетические данные и выйти")
    args = parser.parse_args()

    conn = db_connect()
    try:
        if args.clear:
            clear_synthetic(conn)
            return

        desks = load_desks(conn)
        if not desks:
            print("Нет рабочих мест. Запустите seed.sql / docker compose.", file=sys.stderr)
            sys.exit(1)

        user_ids = ensure_users(conn, args.users)
        print(f"Генерация броней: {len(desks)} мест, fill={args.fill_rate}, "
              f"дней -{args.days_back}/+{args.days_forward}...")

        bookings = generate_bookings(
            desks,
            user_ids,
            args.days_back,
            args.days_forward,
            args.fill_rate,
            args.weekend_rate,
            args.cancel_ratio,
            args.seed,
        )
        print(f"Сгенерировано записей: {len(bookings)}")
        inserted = insert_bookings(conn, bookings)
        print(f"Вставлено в БД: {inserted}")
        print_stats(conn)
    finally:
        conn.close()


if __name__ == "__main__":
    main()
