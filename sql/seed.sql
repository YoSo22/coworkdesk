-- CoworkDesk: тестовые данные

-- Зоны ---------------------------------------------------------------------
INSERT INTO zones (id, name, description) VALUES
    (1, 'Open Space',  'Большой открытый зал с общими столами'),
    (2, 'Тихая зона',  'Места для сосредоточенной работы без разговоров'),
    (3, 'Переговорные','Изолированные комнаты для встреч')
ON CONFLICT (id) DO NOTHING;
SELECT setval('zones_id_seq', (SELECT MAX(id) FROM zones));

-- Тарифы -------------------------------------------------------------------
INSERT INTO tariffs (zone_id, price_per_hour) VALUES
    (1, 150.00),
    (2, 200.00),
    (3, 500.00);

-- Места: Open Space A-001..A-080 (часть у окна / с монитором) --------------
INSERT INTO desks (zone_id, code, has_monitor, near_window)
SELECT 1,
       'A-' || lpad(g::text, 3, '0'),
       (g % 3 = 0),
       (g % 5 = 0)
FROM generate_series(1, 80) AS g;

-- Места: Тихая зона B-001..B-050 ------------------------------------------
INSERT INTO desks (zone_id, code, has_monitor, near_window)
SELECT 2,
       'B-' || lpad(g::text, 3, '0'),
       (g % 2 = 0),
       (g % 4 = 0)
FROM generate_series(1, 50) AS g;

-- Места: Переговорные C-01..C-12 ------------------------------------------
INSERT INTO desks (zone_id, code, has_monitor, near_window)
SELECT 3,
       'C-' || lpad(g::text, 2, '0'),
       TRUE,
       (g % 2 = 0)
FROM generate_series(1, 12) AS g;

-- Пользователи (пароли: admin123 / user123) --------------------------------
INSERT INTO users (email, name, role, password_hash) VALUES
    ('admin@coworkdesk.local', 'Администратор', 'admin',
     '$sha256$a1b2c3d4e5f60718293a4b5c6d7e8f90$0212b518b03b50cc62a0dadc9e897f48190e21e0af3ba93665b4b0085885e265'),
    ('ivan@example.com', 'Иван Петров', 'user',
     '$sha256$b2c3d4e5f60718293a4b5c6d7e8f901a2$ea72e304c643d38541dfe825aa8f553cb771c52dd98776bfa8f0343138a74fb2'),
    ('maria@example.com', 'Мария Смирнова', 'user',
     '$sha256$c3d4e5f60718293a4b5c6d7e8f901a2b3$d17c350b8c24582568189e26bf33cd79292656c636f11c76745a280427e6c5ea')
ON CONFLICT (email) DO UPDATE SET
    password_hash = EXCLUDED.password_hash,
    role = EXCLUDED.role;
