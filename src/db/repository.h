#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "db/connection.h"
#include "auth/auth_context.h"

namespace coworkdesk {

struct Zone {
    int         id;
    std::string name;
};

struct Desk {
    int         id;
    std::string code;
    int         zoneId;
    bool        hasMonitor;
    bool        nearWindow;
};

struct BookingInfo {
    int         id;
    std::string deskCode;
    std::string startTime;
    std::string endTime;
    std::string status;
};

struct ZoneOccupancy {
    int         zoneId;
    std::string zoneName;
    int         totalDesks;
    int         bookedDesks;     // число мест с хотя бы одной бронью в периоде
    double      occupancyPct;    // процент занятости
    double      revenue;         // выручка за период по тарифу зоны
};

// Результат попытки бронирования.
enum class BookingResult {
    Success,
    Conflict,     // место уже занято на это время
    Error
};

// Репозиторий — набор операций над БД. Все методы принимают соединение
// явно, поэтому одинаково работают и с пулом, и с выделенным на поток
// соединением (для параллельных алгоритмов).
namespace repo {

// --- Пользователи ---------------------------------------------------------
int registerUser(PgConnection& c, const std::string& email,
                 const std::string& name, const std::string& passwordHash);

// Проверка email + пароля. Возвращает данные пользователя или false.
bool authenticate(PgConnection& c, const std::string& email,
                  const std::string& passwordHash,
                  AuthContext& outUser);

// Получить пользователя по id (для валидации сессии).
bool getUserById(PgConnection& c, int userId, AuthContext& outUser);

// --- Зоны и места ---------------------------------------------------------
std::vector<Zone> listZones(PgConnection& c);

// Свободные места в зоне на интервал [start, end). Используется параллельным
// поиском (по одному вызову на зону в отдельном потоке).
std::vector<Desk> searchFreeDesks(PgConnection& c, int zoneId,
                                  const std::string& start,
                                  const std::string& end);

int addDesk(PgConnection& c, int zoneId, const std::string& code,
            bool hasMonitor, bool nearWindow);

// --- Бронирования ---------------------------------------------------------
// Бронирует место в транзакции. Возвращает результат; при успехе outBookingId
// содержит id брони.
BookingResult book(PgConnection& c, int userId, int deskId,
                   const std::string& start, const std::string& end,
                   int& outBookingId);

bool cancel(PgConnection& c, int userId, int bookingId);

std::vector<BookingInfo> myBookings(PgConnection& c, int userId);

// --- Отчёты ---------------------------------------------------------------
// Загрузка по одной зоне за период (используется параллельным отчётом).
ZoneOccupancy occupancyForZone(PgConnection& c, int zoneId,
                               const std::string& start,
                               const std::string& end);

// Список id всех зон (для распределения по потокам).
std::vector<int> allZoneIds(PgConnection& c);

}  // namespace repo
}  // namespace coworkdesk
