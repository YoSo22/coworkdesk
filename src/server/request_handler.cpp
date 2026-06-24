#include "server/request_handler.h"

#include <algorithm>
#include <cstdio>
#include <optional>

#include "auth/password.h"
#include "common/protocol.h"
#include "db/repository.h"
#include "parallel/parallel_report.h"
#include "parallel/parallel_search.h"

namespace coworkdesk {

using protocol::ok;
using protocol::err;

namespace {
bool parseBool(const std::string& s) {
    return s == "1" || s == "true" || s == "t" || s == "yes";
}
}  // namespace

std::string RequestHandler::parseSessionField(const std::string& field) {
    const std::string prefix = "session=";
    if (field.rfind(prefix, 0) == 0) return field.substr(prefix.size());
    return {};
}

std::optional<AuthContext> RequestHandler::requireUser(
        const std::string& token) const {
    auto ctx = sessions_.resolve(token);
    if (!ctx || !ctx->isValid()) return std::nullopt;
    return ctx;
}

std::optional<AuthContext> RequestHandler::requireAdmin(
        const std::string& token) const {
    auto ctx = requireUser(token);
    if (!ctx || !ctx->isAdmin()) return std::nullopt;
    return ctx;
}

std::string RequestHandler::sessionOk(const std::string& token,
                                      const AuthContext& user,
                                      const std::vector<std::string>& extra) {
    std::vector<std::string> fields = {
        "session=" + token,
        "user_id=" + std::to_string(user.userId),
        "role=" + user.role,
        "name=" + user.name
    };
    fields.insert(fields.end(), extra.begin(), extra.end());
    return ok(fields);
}

std::string RequestHandler::handle(const std::string& request) {
    auto f = protocol::split(request);
    if (f.empty() || f[0].empty()) return err("Пустой запрос");

    const std::string& cmd = f[0];
    try {
        if (cmd == "PING")              return ok({"pong"});
        if (cmd == "REGISTER")          return cmdRegister(f);
        if (cmd == "LOGIN")             return cmdLogin(f);
        if (cmd == "LOGOUT")            return cmdLogout(f);
        if (cmd == "LIST_ZONES")        return cmdListZones();
        if (cmd == "SEARCH")            return cmdSearch(f);
        if (cmd == "BOOK")              return cmdBook(f);
        if (cmd == "CANCEL")            return cmdCancel(f);
        if (cmd == "MY_BOOKINGS")       return cmdMyBookings(f);
        if (cmd == "ADD_DESK")          return cmdAddDesk(f);
        if (cmd == "REPORT_OCCUPANCY")  return cmdReportOccupancy(f);
        return err("Неизвестная команда: " + cmd);
    } catch (const DbError& e) {
        return err(std::string("Ошибка БД: ") + e.what());
    } catch (const std::exception& e) {
        return err(std::string("Ошибка: ") + e.what());
    }
}

std::string RequestHandler::cmdRegister(const std::vector<std::string>& f) {
    // REGISTER|email|name|password
    if (f.size() < 4) return err("REGISTER|email|name|password");
    if (f[3].size() < 4) return err("Пароль должен быть не короче 4 символов");

    auto lease = pool_.lease();
    std::string hash = auth::hashPassword(f[3]);
    int id = repo::registerUser(*lease, f[1], f[2], hash);

    AuthContext user;
    user.userId = id;
    user.email  = f[1];
    user.name   = f[2];
    user.role   = "user";
    // Новые пользователи всегда role=user (админ только через БД).
    if (!repo::getUserById(*lease, id, user)) {
        return err("Не удалось создать пользователя");
    }

    std::string token = sessions_.create(user);
    return sessionOk(token, user);
}

std::string RequestHandler::cmdLogin(const std::vector<std::string>& f) {
    // LOGIN|email|password
    if (f.size() < 3) return err("LOGIN|email|password");

    auto lease = pool_.lease();
    AuthContext user;
    if (!repo::authenticate(*lease, f[1], f[2], user)) {
        return err("Неверный email или пароль");
    }

    std::string token = sessions_.create(user);
    return sessionOk(token, user);
}

std::string RequestHandler::cmdLogout(const std::vector<std::string>& f) {
    if (f.size() < 2) return err("LOGOUT|session=TOKEN");
    std::string token = parseSessionField(f[1]);
    if (token.empty()) return err("Требуется session=TOKEN");
    sessions_.revoke(token);
    return ok();
}

std::string RequestHandler::cmdListZones() {
    auto lease = pool_.lease();
    auto zones = repo::listZones(*lease);
    std::string list;
    for (size_t i = 0; i < zones.size(); ++i) {
        if (i) list += ';';
        list += std::to_string(zones[i].id) + ':' + zones[i].name;
    }
    return ok({list});
}

std::string RequestHandler::cmdSearch(const std::vector<std::string>& f) {
    if (f.size() < 3) return err("SEARCH|start|end[|zoneId]");
    const std::string& start = f[1];
    const std::string& end   = f[2];

    std::vector<int> zoneIds;
    if (f.size() >= 4 && !f[3].empty()) {
        zoneIds.push_back(std::stoi(f[3]));
    } else {
        auto lease = pool_.lease();
        zoneIds = repo::allZoneIds(*lease);
    }

    int threads = std::min<int>(static_cast<int>(zoneIds.size()),
                                std::max(1, cfg_.workerThreads));
    auto desks = parallel::searchParallel(cfg_.dbConnInfo, zoneIds,
                                          start, end, threads);

    std::string list;
    for (size_t i = 0; i < desks.size(); ++i) {
        if (i) list += ',';
        list += std::to_string(desks[i].id) + ':' + desks[i].code;
    }
    return ok({"count=" + std::to_string(desks.size()), list});
}

std::string RequestHandler::cmdBook(const std::vector<std::string>& f) {
    // BOOK|session=TOKEN|deskId|start|end
    if (f.size() < 5) return err("BOOK|session=TOKEN|deskId|start|end");
    std::string token = parseSessionField(f[1]);
    auto user = requireUser(token);
    if (!user) return err("Требуется вход пользователя");

    int deskId = std::stoi(f[2]);
    auto lease = pool_.lease();
    int bookingId = 0;
    auto res = repo::book(*lease, user->userId, deskId, f[3], f[4], bookingId);
    switch (res) {
        case BookingResult::Success:
            return ok({"booking_id=" + std::to_string(bookingId)});
        case BookingResult::Conflict:
            return err("Место уже занято на это время");
        default:
            return err("Не удалось создать бронь");
    }
}

std::string RequestHandler::cmdCancel(const std::vector<std::string>& f) {
    if (f.size() < 3) return err("CANCEL|session=TOKEN|bookingId");
    std::string token = parseSessionField(f[1]);
    auto user = requireUser(token);
    if (!user) return err("Требуется вход пользователя");

    auto lease = pool_.lease();
    bool okCancel = repo::cancel(*lease, user->userId, std::stoi(f[2]));
    return okCancel ? ok() : err("Бронь не найдена или уже отменена");
}

std::string RequestHandler::cmdMyBookings(const std::vector<std::string>& f) {
    if (f.size() < 2) return err("MY_BOOKINGS|session=TOKEN");
    std::string token = parseSessionField(f[1]);
    auto user = requireUser(token);
    if (!user) return err("Требуется вход пользователя");

    auto lease = pool_.lease();
    auto bookings = repo::myBookings(*lease, user->userId);
    std::string list;
    for (size_t i = 0; i < bookings.size(); ++i) {
        if (i) list += ';';
        const auto& b = bookings[i];
        list += std::to_string(b.id) + ':' + b.deskCode + ':' +
                b.startTime + ':' + b.endTime + ':' + b.status;
    }
    return ok({"count=" + std::to_string(bookings.size()), list});
}

std::string RequestHandler::cmdAddDesk(const std::vector<std::string>& f) {
    if (f.size() < 6) return err("ADD_DESK|session=TOKEN|zoneId|code|mon|win");
    std::string token = parseSessionField(f[1]);
    auto user = requireAdmin(token);
    if (!user) return err("Требуются права администратора");

    auto lease = pool_.lease();
    int id = repo::addDesk(*lease, std::stoi(f[2]), f[3],
                           parseBool(f[4]), parseBool(f[5]));
    return ok({"desk_id=" + std::to_string(id)});
}

std::string RequestHandler::cmdReportOccupancy(
        const std::vector<std::string>& f) {
    if (f.size() < 4) return err("REPORT_OCCUPANCY|session=TOKEN|start|end");
    std::string token = parseSessionField(f[1]);
    auto user = requireAdmin(token);
    if (!user) return err("Требуются права администратора");

    std::vector<int> zoneIds;
    {
        auto lease = pool_.lease();
        zoneIds = repo::allZoneIds(*lease);
    }
    int threads = std::min<int>(static_cast<int>(zoneIds.size()),
                                std::max(1, cfg_.workerThreads));
    auto rep = parallel::reportParallel(cfg_.dbConnInfo, zoneIds,
                                        f[2], f[3], threads);
    std::string list;
    for (size_t i = 0; i < rep.size(); ++i) {
        if (i) list += ';';
        const auto& z = rep[i];
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.1f", z.occupancyPct);
        std::string occ = buf;
        std::snprintf(buf, sizeof(buf), "%.2f", z.revenue);
        std::string rev = buf;
        list += z.zoneName + ':' + std::to_string(z.bookedDesks) + '/' +
                std::to_string(z.totalDesks) + ':' + occ + "%:" + rev;
    }
    return ok({list});
}

}  // namespace coworkdesk
