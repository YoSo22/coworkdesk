-- Миграция: пароли для существующей БД
ALTER TABLE users ADD COLUMN IF NOT EXISTS password_hash VARCHAR(128) NOT NULL DEFAULT '';
