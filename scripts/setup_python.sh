#!/usr/bin/env bash
# Подготовка Python-окружения для scripts/
set -e
cd "$(dirname "$0")/.."

if ! python3 -m venv scripts/.venv 2>/dev/null; then
  echo "Нужен пакет: sudo apt install python3-venv python3-pip"
  echo "Или: pip3 install --user --break-system-packages -r scripts/requirements.txt"
  exit 1
fi

scripts/.venv/bin/pip install -r scripts/requirements.txt
echo "Готово. Активируйте: source scripts/.venv/bin/activate"
