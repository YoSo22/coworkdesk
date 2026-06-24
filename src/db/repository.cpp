#include "db/repository.h"

#include <stdexcept>

#include "auth/password.h"

namespace coworkdesk {
namespace repo {

namespace {
int toInt(const std::string& s) {
    try { return std::stoi(s); } catch (...) { return 0; }
}
double toDouble(const std::string& s) {
    try { return std::stod(s); } catch (...) { return 0.0; }
}
}  // namespace

// --- Пользователи ---------------------------------------------------------

int registerUser(PgConnection& c, const std::string& email,
                 const std::string& name, const std::string& passwordHash) {
    PgResult r = c.execParams(
        "INSERT INTO users(email, name, password_hash) VALUES($1, $2, $3) "
        "ON CONFLICT (email) DO UPDATE SET "
        "  name = EXCLUDED.name, password_hash = EXCLUDED.password_hash "
        "RETURNING id",
        {email, name, passwordHash});
    if (r.rows() == 0) throw DbError("registerUser: пустой результат");
    return toInt(r.get(0, 0));
}

bool authenticate(PgConnection& c, const std::string& email,
                  const std::string& password,
                  AuthContext& outUser) {
    PgResult r = c.execParams(
        "SELECT id, name, role, password_hash FROM users WHERE email = $1",
        {email});
    if (r.rows() == 0) return false;
    std::string stored = r.get(0, 3);
    if (!auth::verifyPassword(password, stored)) return false;
    outUser.userId = toInt(r.get(0, 0));
    outUser.name   = r.get(0, 1);
    outUser.role   = r.get(0, 2);
    outUser.email  = email;
    return true;
}

bool getUserById(PgConnection& c, int userId, AuthContext& outUser) {
    PgResult r = c.execParams(
        "SELECT email, name, role FROM users WHERE id = $1",
        {std::to_string(userId)});
    if (r.rows() == 0) return false;
    outUser.userId = userId;
    outUser.email  = r.get(0, 0);
    outUser.name   = r.get(0, 1);
    outUser.role   = r.get(0, 2);
    return true;
}

// --- Зоны и места ---------------------------------------------------------

std::vector<Zone> listZones(PgConnection& c) {
    PgResult r = c.exec("SELECT id, name FROM zones ORDER BY id");
    std::vector<Zone> out;
    out.reserve(r.rows());
    for (int i = 0; i < r.rows(); ++i) {
        out.push_back({toInt(r.get(i, 0)), r.get(i, 1)});
    }
    return out;
}

std::vector<int> allZoneIds(PgConnection& c) {
    PgResult r = c.exec("SELECT id FROM zones ORDER BY id");
    std::vector<int> out;
    out.reserve(r.rows());
    for (int i = 0; i < r.rows(); ++i) out.push_back(toInt(r.get(i, 0)));
    return out;
}

std::vector<Desk> searchFreeDesks(PgConnection& c, int zoneId,
                                  const std::string& start,
                                  const std::string& end) {
    // Свободно = активное место без пересекающихся активных броней.
    PgResult r = c.execParams(
        "SELECT d.id, d.code, d.zone_id, d.has_monitor, d.near_window "
        "FROM desks d "
        "WHERE d.zone_id = $1 AND d.is_active = TRUE "
        "  AND NOT EXISTS ( "
        "    SELECT 1 FROM bookings b "
        "    WHERE b.desk_id = d.id AND b.status = 'active' "
        "      AND tstzrange(b.start_time, b.end_time) "
        "          && tstzrange($2::timestamptz, $3::timestamptz) "
        "  ) "
        "ORDER BY d.code",
        {std::to_string(zoneId), start, end});

    std::vector<Desk> out;
    out.reserve(r.rows());
    for (int i = 0; i < r.rows(); ++i) {
        out.push_back({
            toInt(r.get(i, 0)),
            r.get(i, 1),
            toInt(r.get(i, 2)),
            r.get(i, 3) == "t",
            r.get(i, 4) == "t"
        });
    }
    return out;
}

int addDesk(PgConnection& c, int zoneId, const std::string& code,
            bool hasMonitor, bool nearWindow) {
    PgResult r = c.execParams(
        "INSERT INTO desks(zone_id, code, has_monitor, near_window) "
        "VALUES($1, $2, $3, $4) RETURNING id",
        {std::to_string(zoneId), code,
         hasMonitor ? "true" : "false",
         nearWindow ? "true" : "false"});
    return r.rows() ? toInt(r.get(0, 0)) : 0;
}

// --- Бронирования ---------------------------------------------------------

BookingResult book(PgConnection& c, int userId, int deskId,
                   const std::string& start, const std::string& end,
                   int& outBookingId) {
    try {
        c.exec("BEGIN");
        PgResult r = c.execParams(
            "INSERT INTO bookings(user_id, desk_id, start_time, end_time) "
            "VALUES($1, $2, $3::timestamptz, $4::timestamptz) RETURNING id",
            {std::to_string(userId), std::to_string(deskId), start, end});
        outBookingId = r.rows() ? toInt(r.get(0, 0)) : 0;
        c.exec("COMMIT");
        return BookingResult::Success;
    } catch (const DbError& e) {
        // Откатываем транзакцию (соединение в aborted-состоянии).
        try { c.exec("ROLLBACK"); } catch (...) {}
        if (e.isExclusionViolation() || e.isUniqueViolation()) {
            return BookingResult::Conflict;
        }
        return BookingResult::Error;
    }
}

bool cancel(PgConnection& c, int userId, int bookingId) {
    PgResult r = c.execParams(
        "UPDATE bookings SET status = 'cancelled' "
        "WHERE id = $1 AND user_id = $2 AND status = 'active' "
        "RETURNING id",
        {std::to_string(bookingId), std::to_string(userId)});
    return r.rows() > 0;
}

std::vector<BookingInfo> myBookings(PgConnection& c, int userId) {
    PgResult r = c.execParams(
        "SELECT b.id, d.code, "
        "       to_char(b.start_time, 'YYYY-MM-DD HH24:MI'), "
        "       to_char(b.end_time,   'YYYY-MM-DD HH24:MI'), "
        "       b.status "
        "FROM bookings b JOIN desks d ON d.id = b.desk_id "
        "WHERE b.user_id = $1 "
        "ORDER BY b.start_time DESC",
        {std::to_string(userId)});

    std::vector<BookingInfo> out;
    out.reserve(r.rows());
    for (int i = 0; i < r.rows(); ++i) {
        out.push_back({
            toInt(r.get(i, 0)),
            r.get(i, 1),
            r.get(i, 2),
            r.get(i, 3),
            r.get(i, 4)
        });
    }
    return out;
}

// --- Отчёты ---------------------------------------------------------------

ZoneOccupancy occupancyForZone(PgConnection& c, int zoneId,
                               const std::string& start,
                               const std::string& end) {
    PgResult r = c.execParams(
        "WITH z_desks AS ( "
        "    SELECT id FROM desks WHERE zone_id = $1 AND is_active = TRUE "
        "), p AS ( "
        "    SELECT tstzrange($2::timestamptz, $3::timestamptz) AS rng "
        ") "
        "SELECT "
        "  (SELECT name FROM zones WHERE id = $1), "
        "  (SELECT COUNT(*) FROM z_desks), "
        "  (SELECT COUNT(DISTINCT b.desk_id) "
        "     FROM bookings b JOIN z_desks d ON d.id = b.desk_id, p "
        "     WHERE b.status = 'active' "
        "       AND tstzrange(b.start_time, b.end_time) && p.rng), "
        "  COALESCE(( "
        "     SELECT SUM(EXTRACT(EPOCH FROM (b.end_time - b.start_time)) / 3600.0) "
        "     FROM bookings b JOIN z_desks d ON d.id = b.desk_id, p "
        "     WHERE b.status = 'active' "
        "       AND tstzrange(b.start_time, b.end_time) && p.rng), 0) "
        "  * COALESCE((SELECT price_per_hour FROM tariffs WHERE zone_id = $1 LIMIT 1), 0)",
        {std::to_string(zoneId), start, end});

    ZoneOccupancy z;
    z.zoneId      = zoneId;
    z.zoneName    = r.get(0, 0);
    z.totalDesks  = toInt(r.get(0, 1));
    z.bookedDesks = toInt(r.get(0, 2));
    z.revenue     = toDouble(r.get(0, 3));
    z.occupancyPct = z.totalDesks > 0
        ? (100.0 * z.bookedDesks / z.totalDesks) : 0.0;
    return z;
}

}  // namespace repo
}  // namespace coworkdesk
