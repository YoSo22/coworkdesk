-- Установить пароли для существующих пользователей (admin123 / user123)
UPDATE users SET password_hash = '$sha256$a1b2c3d4e5f60718293a4b5c6d7e8f90$0212b518b03b50cc62a0dadc9e897f48190e21e0af3ba93665b4b0085885e265'
WHERE email = 'admin@coworkdesk.local';

UPDATE users SET password_hash = '$sha256$b2c3d4e5f60718293a4b5c6d7e8f901a2$ea72e304c643d38541dfe825aa8f553cb771c52dd98776bfa8f0343138a74fb2'
WHERE email = 'ivan@example.com';

UPDATE users SET password_hash = '$sha256$c3d4e5f60718293a4b5c6d7e8f901a2b3$d17c350b8c24582568189e26bf33cd79292656c636f11c76745a280427e6c5ea'
WHERE email = 'maria@example.com';
