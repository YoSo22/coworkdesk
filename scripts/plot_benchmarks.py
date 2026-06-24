#!/usr/bin/env python3
"""
Графики для курсового проекта CoworkDesk.

1) Запускает coworkdesk_bench (search / report / load) и строит графики speedup.
2) Читает загрузку из PostgreSQL и строит диаграммы заполняемости.

Использование:
  pip install -r scripts/requirements.txt
  python scripts/plot_benchmarks.py
  python scripts/plot_benchmarks.py --skip-bench          # только графики по БД
  python scripts/plot_benchmarks.py --bench ./build/coworkdesk_bench
  python scripts/plot_benchmarks.py --threads 1,2,4,8 --search-reps 300

Результаты сохраняются в scripts/output/
"""

from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
from dataclasses import dataclass
from datetime import datetime, timedelta
from pathlib import Path
from typing import Dict, List, Optional, Tuple

try:
    import matplotlib.pyplot as plt
    import matplotlib.dates as mdates
    import psycopg2
except ImportError:
    print("Установите зависимости: pip install -r scripts/requirements.txt", file=sys.stderr)
    sys.exit(1)

SCRIPT_DIR = Path(__file__).resolve().parent
OUTPUT_DIR = SCRIPT_DIR / "output"
BENCH_LINE = re.compile(
    r"^(sequential|parallel x(\d+))\s+\|\s+([\d.]+) ms.*speedup\s+([\d.]+)x",
    re.MULTILINE,
)
LOAD_LINE = re.compile(
    r"^(успешных запросов|общее время|throughput|средняя задержка)\s*:\s*(.+)$",
    re.MULTILINE,
)


@dataclass
class BenchRow:
    label: str
    threads: int
    time_ms: float
    speedup: float


def db_connect():
    dsn = os.environ.get(
        "COWORKDESK_DB",
        "host=localhost port=5432 dbname=coworkdesk user=coworker password=coworkpass",
    )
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


def run_bench(bench_bin: Path, mode: str, *extra: str) -> str:
    cmd = [str(bench_bin), mode, *extra]
    print(f"  $ {' '.join(cmd)}")
    result = subprocess.run(cmd, capture_output=True, text=True, check=False)
    out = result.stdout + result.stderr
    if result.returncode != 0:
        print(out, file=sys.stderr)
        raise RuntimeError(f"Бенчмарк {mode} завершился с кодом {result.returncode}")
    return out


def parse_bench_output(text: str) -> List[BenchRow]:
    rows: List[BenchRow] = []
    for m in BENCH_LINE.finditer(text):
        label, threads_s, ms_s, speedup_s = m.groups()
        threads = 1 if label == "sequential" else int(threads_s)
        rows.append(BenchRow(label, threads, float(ms_s), float(speedup_s)))
    return rows


def plot_speedup(rows: List[BenchRow], title: str, out_path: Path) -> None:
    parallel = [r for r in rows if r.threads >= 1]
    if not parallel:
        print(f"  [пропуск] нет данных для {title}")
        return

    threads = [r.threads for r in parallel]
    times = [r.time_ms for r in parallel]
    speedups = [r.speedup for r in parallel]

    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(11, 4.5))
    fig.suptitle(title, fontsize=13, fontweight="bold")

    colors = ["#4a90d9" if t == 1 else "#3dd68c" for t in threads]
    ax1.bar([str(t) for t in threads], times, color=colors, edgecolor="#2d3a4f")
    ax1.set_xlabel("Число потоков")
    ax1.set_ylabel("Время (мс)")
    ax1.set_title("Время выполнения")
    ax1.grid(axis="y", alpha=0.3)

    ax2.plot(threads, speedups, "o-", color="#f5a623", linewidth=2, markersize=8)
    ax2.axhline(1.0, color="#888", linestyle="--", linewidth=1)
    ax2.set_xlabel("Число потоков")
    ax2.set_ylabel("Ускорение (speedup)")
    ax2.set_title("Ускорение относительно sequential")
    ax2.grid(alpha=0.3)

    plt.tight_layout()
    fig.savefig(out_path, dpi=150, bbox_inches="tight")
    plt.close(fig)
    print(f"  → {out_path}")


def plot_load_results(load_outputs: List[Tuple[int, str]], out_path: Path) -> None:
    clients_list = []
    throughput = []
    latency = []

    for clients, text in load_outputs:
        data = dict(LOAD_LINE.findall(text))
        if "throughput" not in data:
            continue
        clients_list.append(clients)
        throughput.append(float(data["throughput"].split()[0]))
        lat_str = data.get("средняя задержка", "0").split()[0]
        latency.append(float(lat_str))

    if not clients_list:
        print("  [пропуск] нет данных load")
        return

    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(11, 4.5))
    fig.suptitle("Нагрузочный тест сервера (режим load)", fontsize=13, fontweight="bold")

    ax1.bar([str(c) for c in clients_list], throughput, color="#4a90d9", edgecolor="#2d3a4f")
    ax1.set_xlabel("Параллельных клиентов")
    ax1.set_ylabel("Запросов/сек")
    ax1.set_title("Пропускная способность")
    ax1.grid(axis="y", alpha=0.3)

    ax2.bar([str(c) for c in clients_list], latency, color="#e85d5d", edgecolor="#2d3a4f")
    ax2.set_xlabel("Параллельных клиентов")
    ax2.set_ylabel("мс")
    ax2.set_title("Средняя задержка")
    ax2.grid(axis="y", alpha=0.3)

    plt.tight_layout()
    fig.savefig(out_path, dpi=150, bbox_inches="tight")
    plt.close(fig)
    print(f"  → {out_path}")


def fetch_zone_occupancy(conn) -> List[Tuple[str, int, int]]:
    with conn.cursor() as cur:
        cur.execute(
            """
            SELECT z.name,
                   COUNT(DISTINCT b.desk_id) FILTER (
                       WHERE b.status = 'active'
                         AND tstzrange(b.start_time, b.end_time)
                             && tstzrange(now(), now() + interval '7 days')
                   ),
                   COUNT(d.id)
            FROM zones z
            JOIN desks d ON d.zone_id = z.id AND d.is_active
            LEFT JOIN bookings b ON b.desk_id = d.id
            GROUP BY z.id, z.name
            ORDER BY z.id
            """
        )
        return cur.fetchall()


def fetch_hourly_occupancy(conn, days: int = 14) -> List[Tuple[datetime, int, int]]:
    """Сколько мест занято по часам (суммарно по всем зонам)."""
    with conn.cursor() as cur:
        cur.execute(
            """
            WITH hours AS (
                SELECT generate_series(
                    date_trunc('hour', now()),
                    date_trunc('hour', now()) + %s * interval '1 day',
                    interval '1 hour'
                ) AS h
            ),
            active AS (
                SELECT desk_id, start_time, end_time
                FROM bookings
                WHERE status = 'active'
                  AND end_time >= now()
                  AND start_time <= now() + %s * interval '1 day'
            )
            SELECT h.h,
                   COUNT(DISTINCT a.desk_id),
                   (SELECT COUNT(*) FROM desks WHERE is_active)
            FROM hours h
            LEFT JOIN active a
              ON tstzrange(a.start_time, a.end_time) @> h.h
            GROUP BY h.h
            ORDER BY h.h
            """,
            (days, days),
        )
        return cur.fetchall()


def plot_db_occupancy(conn, out_dir: Path) -> None:
    zones = fetch_zone_occupancy(conn)
    if zones:
        names = [z[0] for z in zones]
        booked = [z[1] for z in zones]
        total = [z[2] for z in zones]
        free = [t - b for t, b in zip(total, booked)]
        pct = [100.0 * b / t if t else 0 for b, t in zip(booked, total)]

        fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(11, 4.5))
        fig.suptitle("Загрузка коворкинга (ближайшие 7 дней)", fontsize=13, fontweight="bold")

        x = range(len(names))
        ax1.bar(x, booked, label="Занято", color="#e85d5d")
        ax1.bar(x, free, bottom=booked, label="Свободно", color="#3dd68c")
        ax1.set_xticks(list(x))
        ax1.set_xticklabels(names, rotation=15, ha="right")
        ax1.set_ylabel("Мест")
        ax1.legend()
        ax1.grid(axis="y", alpha=0.3)

        ax2.bar(names, pct, color="#4a90d9", edgecolor="#2d3a4f")
        ax2.set_ylabel("% занятости")
        ax2.set_ylim(0, 100)
        ax2.tick_params(axis="x", rotation=15)
        ax2.grid(axis="y", alpha=0.3)

        plt.tight_layout()
        p = out_dir / "occupancy_by_zone.png"
        fig.savefig(p, dpi=150, bbox_inches="tight")
        plt.close(fig)
        print(f"  → {p}")

    hourly = fetch_hourly_occupancy(conn)
    if hourly:
        times = [r[0] for r in hourly]
        booked = [r[1] for r in hourly]
        total = hourly[0][2] if hourly else 1
        pct = [100.0 * b / total for b in booked]

        fig, ax = plt.subplots(figsize=(12, 4.5))
        ax.fill_between(times, pct, alpha=0.35, color="#4a90d9")
        ax.plot(times, pct, color="#4a90d9", linewidth=1.5)
        ax.set_title("Почасовая загрузка (все зоны, ближайшие 14 дней)")
        ax.set_ylabel("% занятых мест")
        ax.set_ylim(0, 100)
        ax.xaxis.set_major_formatter(mdates.DateFormatter("%d.%m %H:%M"))
        fig.autofmt_xdate()
        ax.grid(alpha=0.3)

        p = out_dir / "occupancy_hourly.png"
        fig.savefig(p, dpi=150, bbox_inches="tight")
        plt.close(fig)
        print(f"  → {p}")


def find_bench_binary(explicit: Optional[str]) -> Path:
    if explicit:
        p = Path(explicit)
        if p.is_file():
            return p
        raise FileNotFoundError(f"Не найден: {p}")

    candidates = [
        SCRIPT_DIR.parent / "build" / "coworkdesk_bench",
        Path("/mnt/c/Users/admin-max/Projects/coworkdesk/build/coworkdesk_bench"),
    ]
    for c in candidates:
        if c.is_file():
            return c
    raise FileNotFoundError(
        "Соберите бенчмарк: cmake --build build\n"
        "Или укажите путь: --bench ./build/coworkdesk_bench"
    )


def main() -> None:
    parser = argparse.ArgumentParser(description="Графики CoworkDesk")
    parser.add_argument("--bench", default=None, help="путь к coworkdesk_bench")
    parser.add_argument("--skip-bench", action="store_true", help="не запускать бенчмарк")
    parser.add_argument("--threads", default="1,2,4,8", help="потоки для search/report")
    parser.add_argument("--search-reps", type=int, default=200)
    parser.add_argument("--report-reps", type=int, default=200)
    parser.add_argument("--load-clients", default="10,25,50", help="числа клиентов для load")
    parser.add_argument("--load-per-client", type=int, default=15)
    parser.add_argument("--output", default=str(OUTPUT_DIR))
    args = parser.parse_args()

    out_dir = Path(args.output)
    out_dir.mkdir(parents=True, exist_ok=True)
    print(f"Графики → {out_dir}\n")

    if not args.skip_bench:
        bench = find_bench_binary(args.bench)
        threads_csv = args.threads

        print("=== Бенчмарк: search ===")
        search_out = run_bench(bench, "search", str(args.search_reps), threads_csv)
        plot_speedup(
            parse_bench_output(search_out),
            f"Параллельный поиск свободных мест (reps={args.search_reps})",
            out_dir / "speedup_search.png",
        )

        print("\n=== Бенчмарк: report ===")
        report_out = run_bench(bench, "report", str(args.report_reps), threads_csv)
        plot_speedup(
            parse_bench_output(report_out),
            f"Параллельный отчёт о загрузке (reps={args.report_reps})",
            out_dir / "speedup_report.png",
        )

        print("\n=== Бенчмарк: load ===")
        load_outputs = []
        for clients in args.load_clients.split(","):
            clients = clients.strip()
            if not clients:
                continue
            text = run_bench(bench, "load", clients, str(args.load_per_client))
            load_outputs.append((int(clients), text))
        plot_load_results(load_outputs, out_dir / "load_throughput.png")

    print("\n=== Графики по данным БД ===")
    conn = db_connect()
    try:
        plot_db_occupancy(conn, out_dir)
    finally:
        conn.close()

    print("\nГотово.")


if __name__ == "__main__":
    main()
