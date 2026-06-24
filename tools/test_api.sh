#!/usr/bin/env bash
set -e
sleep 2
COOKIE=/tmp/cw_test_cookies.txt
rm -f "$COOKIE"

echo "=== LOGIN user ==="
curl -s -c "$COOKIE" -X POST http://127.0.0.1:8080/api/login \
  -H 'Content-Type: application/json' \
  -d '{"email":"ivan@example.com","password":"user123"}'
echo

echo "=== ME (cookie) ==="
curl -s -b "$COOKIE" http://127.0.0.1:8080/api/me
echo

echo "=== BOOK without cookie (expect 401) ==="
curl -s -w "\nHTTP %{http_code}\n" -X POST http://127.0.0.1:8080/api/book \
  -H 'Content-Type: application/json' \
  -d '{"deskId":1,"start":"2026-08-01 10:00:00","end":"2026-08-01 18:00:00"}'
echo

echo "=== BOOK with cookie ==="
curl -s -b "$COOKIE" -X POST http://127.0.0.1:8080/api/book \
  -H 'Content-Type: application/json' \
  -d '{"deskId":1,"start":"2026-08-01 10:00:00","end":"2026-08-01 18:00:00"}'
echo

echo "=== ADMIN desk as user (expect 403) ==="
curl -s -w "\nHTTP %{http_code}\n" -b "$COOKIE" -X POST http://127.0.0.1:8080/api/admin/desks \
  -H 'Content-Type: application/json' \
  -d '{"zoneId":1,"code":"Z-99","hasMonitor":false,"nearWindow":false}'
echo

echo "=== LOGIN admin ==="
curl -s -c /tmp/cw_admin.txt -X POST http://127.0.0.1:8080/api/login \
  -H 'Content-Type: application/json' \
  -d '{"email":"admin@coworkdesk.local","password":"admin123"}'
echo

echo "=== ADMIN report ==="
curl -s -b /tmp/cw_admin.txt "http://127.0.0.1:8080/api/admin/report?start=2026-06-01%2000:00:00&end=2026-12-01%2000:00:00" | head -c 200
echo "..."

echo "=== INDEX HTML ==="
curl -s -o /dev/null -w "HTTP %{http_code}\n" http://127.0.0.1:8080/
