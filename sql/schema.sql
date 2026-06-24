-- CoworkDesk: схема базы данных
-- PostgreSQL 14+

CREATE EXTENSION IF NOT EXISTS btree_gist;

-- Пользователи -------------------------------------------------------------
CREATE TABLE IF NOT EXISTS users (
    id          SERIAL PRIMARY KEY,
    email       VARCHAR(255) UNIQUE NOT NULL,
    name        VARCHAR(100) NOT NULL,
    role        VARCHAR(20)  NOT NULL DEFAULT 'user',  -- 'user' | 'admin'
    password_hash VARCHAR(128) NOT NULL DEFAULT '',
    created_at  TIMESTAMPTZ  NOT NULL DEFAULT now()
);

-- Зоны коворкинга ----------------------------------------------------------
CREATE TABLE IF NOT EXISTS zones (
    id          SERIAL PRIMARY KEY,
    name        VARCHAR(100) NOT NULL,
    description TEXT
);

-- Рабочие места ------------------------------------------------------------
CREATE TABLE IF NOT EXISTS desks (
    id          SERIAL PRIMARY KEY,
    zone_id     INT NOT NULL REFERENCES zones(id) ON DELETE CASCADE,
    code        VARCHAR(20) NOT NULL,
    has_monitor BOOLEAN NOT NULL DEFAULT FALSE,
    near_window BOOLEAN NOT NULL DEFAULT FALSE,
    is_active   BOOLEAN NOT NULL DEFAULT TRUE,
    UNIQUE (zone_id, code)
);

-- Тарифы (руб/час) ---------------------------------------------------------
CREATE TABLE IF NOT EXISTS tariffs (
    id             SERIAL PRIMARY KEY,
    zone_id        INT NOT NULL REFERENCES zones(id) ON DELETE CASCADE,
    price_per_hour NUMERIC(8,2) NOT NULL
);

-- Бронирования -------------------------------------------------------------
CREATE TABLE IF NOT EXISTS bookings (
    id          SERIAL PRIMARY KEY,
    user_id     INT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    desk_id     INT NOT NULL REFERENCES desks(id) ON DELETE CASCADE,
    start_time  TIMESTAMPTZ NOT NULL,
    end_time    TIMESTAMPTZ NOT NULL,
    status      VARCHAR(20) NOT NULL DEFAULT 'active',  -- active | cancelled
    created_at  TIMESTAMPTZ NOT NULL DEFAULT now(),
    CHECK (end_time > start_time)
);

-- Главная защита от двойной брони: запрет пересечения активных интервалов
-- на одном рабочем месте. Реализуется на уровне СУБД.
ALTER TABLE bookings DROP CONSTRAINT IF EXISTS no_overlap;
ALTER TABLE bookings ADD CONSTRAINT no_overlap
    EXCLUDE USING gist (
        desk_id WITH =,
        tstzrange(start_time, end_time) WITH &&
    ) WHERE (status = 'active');

-- Индексы ------------------------------------------------------------------
CREATE INDEX IF NOT EXISTS idx_bookings_desk_time ON bookings(desk_id, start_time, end_time);
CREATE INDEX IF NOT EXISTS idx_bookings_user      ON bookings(user_id);
CREATE INDEX IF NOT EXISTS idx_bookings_status    ON bookings(status);
CREATE INDEX IF NOT EXISTS idx_desks_zone         ON desks(zone_id);
