# CoworkDesk

Многопоточный сервис бронирования рабочих мест в коворкинге.
Курсовой проект по дисциплинам «Основы параллельных вычислений» и «Базы данных».

- **Язык:** C++17
- **СУБД:** PostgreSQL (доступ через `libpq`)
- **Параллелизм:** POSIX threads (`pthread`)
- **Транспорт:** TCP (CLI) + HTTP (веб-интерфейс)
- **Авторизация:** пароли (SHA-256), сессии в cookie, роли `user` / `admin`

---

## 1. Что демонстрирует проект

| Механизм POSIX threads | Где используется |
|------------------------|------------------|
| `pthread_create` / `pthread_join` | пул потоков сервера, параллельный поиск и отчёты |
| `pthread_mutex_t` | пул соединений с БД, слияние результатов поиска |
| `pthread_cond_t` | очередь задач «производитель–потребитель», ожидание свободного соединения |
| `pthread_cond_broadcast` | корректная остановка пула потоков |
| Соединение libpq на поток | `libpq` не потокобезопасен — у каждого потока своё `PGconn` |

Бизнес-сценарии, в которых параллелизм естественен:

1. **Многопоточный сервер** — много клиентов одновременно (`ThreadPool`).
2. **Параллельный поиск** свободных мест (разбиение работы по потокам).
3. **Параллельные отчёты** о загрузке зон.
4. **Конкурентная бронь** одного места — защита от двойной продажи на уровне СУБД.

---

## 2. Архитектура

```text
 Клиенты (TCP)          CoworkDesk Server (C++)                PostgreSQL
┌───────────┐   accept  ┌───────────────────────────┐
│  client   │──────────▶│  main thread (accept loop) │
│  client   │           │             │              │
│   bench   │           │   ThreadPool (pthread)     │  libpq    ┌──────────┐
└───────────┘           │   W1  W2  W3 ... WN ────────┼──────────▶│ zones    │
                        │        │                    │          │ desks    │
                        │  ConnectionPool (mutex/cond)│          │ bookings │
                        │   conn conn conn ...        │          │ ...      │
                        └───────────────────────────┘          └──────────┘
```

---

## 3. Структура репозитория

```text
coworkdesk/
├── CMakeLists.txt
├── docker-compose.yml          # PostgreSQL + автозагрузка схемы и данных
├── sql/
│   ├── schema.sql              # таблицы, EXCLUDE-ограничение, индексы
│   └── seed.sql                # 3 зоны, ~140 мест, тарифы, пользователи
└── src/
    ├── common/   protocol, config, timer, tcp_client (header-only)
    ├── db/       connection (libpq), connection_pool (pthread), repository
    ├── parallel/ thread_pool, parallel_search, parallel_report
    ├── server/   tcp_server, request_handler, main_server
    ├── client/   main_client (интерактивное меню)
    └── benchmark/main_benchmark (нагрузочные тесты)
```

Сборка даёт три бинарника: `coworkdesk_server`, `coworkdesk_client`, `coworkdesk_bench`.

---

## 4. Подготовка окружения (WSL Ubuntu)

### 4.1. Установить инструменты сборки и libpq

```bash
sudo apt update
sudo apt install -y build-essential cmake libpq-dev libssl-dev postgresql-client
```

### 4.2. Запустить PostgreSQL

**Вариант A — Docker (рекомендуется).** Запустите Docker Desktop в Windows,
в его настройках включите *Resources → WSL Integration* для дистрибутива
Ubuntu, затем:

```bash
cd /mnt/c/Users/admin-max/Projects/coworkdesk
docker compose up -d
```

Схема (`schema.sql`) и тестовые данные (`seed.sql`) загрузятся автоматически
при первом старте контейнера.

**Вариант B — нативный PostgreSQL в WSL** (если Docker недоступен):

```bash
sudo apt install -y postgresql
sudo service postgresql start
sudo -u postgres psql -c "CREATE USER coworker WITH PASSWORD 'coworkpass';"
sudo -u postgres psql -c "CREATE DATABASE coworkdesk OWNER coworker;"
psql "host=localhost dbname=coworkdesk user=coworker password=coworkpass" -f sql/schema.sql
psql "host=localhost dbname=coworkdesk user=coworker password=coworkpass" -f sql/seed.sql
```

---

## 5. Сборка

```bash
cd /mnt/c/Users/admin-max/Projects/coworkdesk
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

Бинарники появятся в `build/`.

---

## 6. Запуск

Терминал 1 — сервер:

```bash
./build/coworkdesk_server
```

Терминал 2 — CLI-клиент:

```bash
./build/coworkdesk_client
```

**Веб-интерфейс** (браузер): [http://127.0.0.1:8080](http://127.0.0.1:8080)

Тестовые учётные записи:

| Email | Пароль | Роль |
|-------|--------|------|
| `ivan@example.com` | `user123` | пользователь |
| `admin@coworkdesk.local` | `admin123` | администратор |

Сессия хранится в cookie `coworkdesk_session` (HttpOnly, 7 суток, продлевается при активности).

### Конфигурация через переменные окружения

| Переменная | По умолчанию | Назначение |
|------------|--------------|------------|
| `COWORKDESK_DB` | `host=localhost port=5432 dbname=coworkdesk user=coworker password=coworkpass` | строка libpq |
| `COWORKDESK_HOST` | `127.0.0.1` | адрес сервера (клиент/бенчмарк) |
| `COWORKDESK_PORT` | `5555` | TCP-порт (CLI) |
| `COWORKDESK_HTTP_PORT` | `8080` | HTTP-порт (веб) |
| `COWORKDESK_SESSION_TTL` | `604800` | время жизни сессии (сек) |
| `COWORKDESK_WEB_ROOT` | `web` | каталог статики |
| `COWORKDESK_THREADS` | `8` | рабочих потоков сервера |
| `COWORKDESK_POOL` | `8` | соединений в пуле БД |

Пример:

```bash
COWORKDESK_THREADS=4 ./build/coworkdesk_server
```

---

## 7. Авторизация и права доступа

### Публичные команды (без входа)
`PING`, `REGISTER`, `LOGIN`, `LIST_ZONES`, `SEARCH`

### Только для вошедшего пользователя
`BOOK`, `CANCEL`, `MY_BOOKINGS` — требуют `session=TOKEN` (TCP) или cookie (HTTP)

### Только для администратора
`ADD_DESK`, `REPORT_OCCUPANCY` — роль `admin` в БД

### TCP-протокол (после LOGIN)
```
LOGIN|email|password  →  OK|session=...|user_id=...|role=...
BOOK|session=TOKEN|deskId|start|end
```

### HTTP API
`POST /api/login`, `GET /api/me`, `GET /api/search`, `POST /api/book`, `GET /api/bookings`,  
`GET /api/admin/report`, `POST /api/admin/desks` — все с cookie `credentials: include`

---

## 8. Протокол TCP (кратко)

Одна команда — одна строка `КОМАНДА|арг1|арг2\n`. Ответ: `OK|...` или `ERR|сообщение`.

| Команда | Пример | Ответ |
|---------|--------|-------|
| `PING` | `PING` | `OK|pong` |
| `REGISTER` | `REGISTER|ivan@ex.com|Иван` | `OK|user_id=5` |
| `LOGIN` | `LOGIN|ivan@ex.com` | `OK|user_id=5|role=user` |
| `LIST_ZONES` | `LIST_ZONES` | `OK|1:Open Space;2:Тихая зона;...` |
| `SEARCH` | `SEARCH|2026-07-01 10:00|2026-07-01 18:00` | `OK|count=130|12:A-001,15:A-004,...` |
| `BOOK` | `BOOK|5|12|2026-07-01 10:00|2026-07-01 18:00` | `OK|booking_id=101` / `ERR|Место уже занято...` |
| `CANCEL` | `CANCEL|5|101` | `OK` |
| `MY_BOOKINGS` | `MY_BOOKINGS|5` | `OK|count=1|101:A-001:...:active` |
| `ADD_DESK` | `ADD_DESK|1|A-099|1|0` | `OK|desk_id=140` |
| `REPORT_OCCUPANCY` | `REPORT_OCCUPANCY|2026-06-01 00:00|2026-07-01 00:00` | `OK|Open Space:3/80:3.8%:1200.00;...` |

Можно тестировать вручную:

```bash
printf 'SEARCH|2026-07-01 10:00|2026-07-01 18:00\n' | nc 127.0.0.1 5555
```

---

## 9. Эксперименты (бенчмарк)

Сервер должен быть запущен для режимов `load` и `race`.

```bash
# Ускорение параллельного поиска (прямо к БД)
./build/coworkdesk_bench search 300 1,2,4,8

# Ускорение параллельных отчётов
./build/coworkdesk_bench report 300 1,2,4,8

# Пропускная способность сервера под нагрузкой
./build/coworkdesk_bench load 50 20

# Корректность: 30 одновременных попыток забронировать одно место
./build/coworkdesk_bench race 1 30
```

Для `race` ожидаемый результат — ровно **одна** успешная бронь.

---

## 10. Защита от двойной брони

Ключевая гарантия — на уровне СУБД (`sql/schema.sql`):

```sql
ALTER TABLE bookings ADD CONSTRAINT no_overlap
    EXCLUDE USING gist (
        desk_id WITH =,
        tstzrange(start_time, end_time) WITH &&
    ) WHERE (status = 'active');
```

Любые два активных бронирования с пересекающимися интервалами на одном месте
невозможны — независимо от того, сколько потоков пытаются вставить запись
одновременно. В C++ конфликт распознаётся по `SQLSTATE 23P01` и
превращается в ответ `ERR|Место уже занято`.
