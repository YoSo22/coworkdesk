#include "server/web_api.h"

#include <algorithm>
#include <cstdio>
#include <optional>
#include <sstream>

#include "auth/password.h"
#include "db/repository.h"
#include "parallel/parallel_report.h"
#include "parallel/parallel_search.h"
#include "server/http_util.h"

namespace coworkdesk {

using http::jsonEscape;
using http::jsonInt;
using http::jsonString;
using http::parseQuery;

WebApi::WebApi(ConnectionPool& pool, SessionManager& sessions, const Config& cfg)
    : pool_(pool), sessions_(sessions), cfg_(cfg) {}

WebApi::Response WebApi::jsonOk(const std::string& jsonBody) {
    return {200, "application/json; charset=utf-8", jsonBody, {}, false};
}

WebApi::Response WebApi::jsonErr(int status, const std::string& message) {
    return {status, "application/json; charset=utf-8",
            "{\"error\":\"" + jsonEscape(message) + "\"}", {}, false};
}

std::string WebApi::makeSessionCookie(const std::string& token) const {
    return std::string(SessionManager::kCookieName) + "=" + token +
           "; Path=/; HttpOnly; Max-Age=" + std::to_string(cfg_.sessionTtlSec) +
           "; SameSite=Lax";
}

WebApi::Response WebApi::cookieSession(const std::string& token,
                                       const AuthContext& user) {
    std::ostringstream oss;
    oss << "{\"user\":{\"id\":" << user.userId
        << ",\"email\":\"" << jsonEscape(user.email) << "\""
        << ",\"name\":\"" << jsonEscape(user.name) << "\""
        << ",\"role\":\"" << jsonEscape(user.role) << "\"}}";
    Response r = jsonOk(oss.str());
    r.setCookie = makeSessionCookie(token);
    return r;
}

std::string WebApi::sessionToken(const std::string& cookieHeader) const {
    return http::cookieValue(cookieHeader, SessionManager::kCookieName);
}

std::optional<AuthContext> WebApi::requireUser(const std::string& token) const {
    auto ctx = sessions_.resolve(token);
    if (!ctx || !ctx->isValid()) return std::nullopt;
    return ctx;
}

std::optional<AuthContext> WebApi::requireAdmin(const std::string& token) const {
    auto ctx = requireUser(token);
    if (!ctx || !ctx->isAdmin()) return std::nullopt;
    return ctx;
}

WebApi::Response WebApi::handle(const std::string& method,
                                const std::string& path,
                                const std::string& query,
                                const std::string& body,
                                const std::string& cookieHeader) {
  try {
    const std::string token = sessionToken(cookieHeader);

    if (method == "GET" && path == "/api/me") {
        auto user = requireUser(token);
        if (!user) return jsonErr(401, "Требуется вход");
        std::ostringstream oss;
        oss << "{\"user\":{\"id\":" << user->userId
            << ",\"email\":\"" << jsonEscape(user->email) << "\""
            << ",\"name\":\"" << jsonEscape(user->name) << "\""
            << ",\"role\":\"" << jsonEscape(user->role) << "\"}}";
        Response r = jsonOk(oss.str());
        if (!token.empty()) r.setCookie = makeSessionCookie(token);
        return r;
    }

    if (method == "POST" && path == "/api/login") {
        std::string email = jsonString(body, "email");
        std::string pass  = jsonString(body, "password");
        if (email.empty() || pass.empty()) {
            return jsonErr(400, "email и password обязательны");
        }
        auto lease = pool_.lease();
        AuthContext user;
        if (!repo::authenticate(*lease, email, pass, user)) {
            return jsonErr(401, "Неверный email или пароль");
        }
        std::string newToken = sessions_.create(user);
        return cookieSession(newToken, user);
    }

    if (method == "POST" && path == "/api/register") {
        std::string email = jsonString(body, "email");
        std::string name  = jsonString(body, "name");
        std::string pass  = jsonString(body, "password");
        if (email.empty() || name.empty() || pass.size() < 4) {
            return jsonErr(400, "email, name и пароль (>=4) обязательны");
        }
        auto lease = pool_.lease();
        std::string hash = auth::hashPassword(pass);
        int id = repo::registerUser(*lease, email, name, hash);
        AuthContext user;
        if (!repo::getUserById(*lease, id, user)) {
            return jsonErr(500, "Ошибка регистрации");
        }
        std::string newToken = sessions_.create(user);
        return cookieSession(newToken, user);
    }

    if (method == "POST" && path == "/api/logout") {
        sessions_.revoke(token);
        Response r = jsonOk("{\"ok\":true}");
        r.clearCookie = true;
        return r;
    }

    if (method == "GET" && path == "/api/zones") {
        auto lease = pool_.lease();
        auto zones = repo::listZones(*lease);
        std::ostringstream oss;
        oss << "{\"zones\":[";
        for (size_t i = 0; i < zones.size(); ++i) {
            if (i) oss << ',';
            oss << "{\"id\":" << zones[i].id
                << ",\"name\":\"" << jsonEscape(zones[i].name) << "\"}";
        }
        oss << "]}";
        return jsonOk(oss.str());
    }

    if (method == "GET" && path == "/api/search") {
        auto q = parseQuery(query);
        std::string start = q.count("start") ? q["start"] : "";
        std::string end   = q.count("end")   ? q["end"]   : "";
        if (start.empty() || end.empty()) {
            return jsonErr(400, "start и end обязательны");
        }
        std::vector<int> zoneIds;
        if (q.count("zone") && !q["zone"].empty()) {
            zoneIds.push_back(std::stoi(q["zone"]));
        } else {
            auto lease = pool_.lease();
            zoneIds = repo::allZoneIds(*lease);
        }
        int threads = std::min<int>(static_cast<int>(zoneIds.size()),
                                    std::max(1, cfg_.workerThreads));
        auto desks = parallel::searchParallel(cfg_.dbConnInfo, zoneIds,
                                              start, end, threads);
        std::ostringstream oss;
        oss << "{\"desks\":[";
        for (size_t i = 0; i < desks.size(); ++i) {
            if (i) oss << ',';
            const auto& d = desks[i];
            oss << "{\"id\":" << d.id
                << ",\"code\":\"" << jsonEscape(d.code) << "\""
                << ",\"zoneId\":" << d.zoneId
                << ",\"hasMonitor\":" << (d.hasMonitor ? "true" : "false")
                << ",\"nearWindow\":" << (d.nearWindow ? "true" : "false")
                << "}";
        }
        oss << "]}";
        return jsonOk(oss.str());
    }

    if (method == "POST" && path == "/api/book") {
        auto user = requireUser(token);
        if (!user) return jsonErr(401, "Требуется вход пользователя");
        int deskId = jsonInt(body, "deskId", 0);
        std::string start = jsonString(body, "start");
        std::string end   = jsonString(body, "end");
        if (deskId <= 0 || start.empty() || end.empty()) {
            return jsonErr(400, "deskId, start, end обязательны");
        }
        auto lease = pool_.lease();
        int bookingId = 0;
        auto res = repo::book(*lease, user->userId, deskId, start, end, bookingId);
        if (res == BookingResult::Conflict) {
            return jsonErr(409, "Место уже занято на это время");
        }
        if (res != BookingResult::Success) {
            return jsonErr(500, "Не удалось создать бронь");
        }
        return jsonOk("{\"bookingId\":" + std::to_string(bookingId) + "}");
    }

    if (method == "POST" && path == "/api/cancel") {
        auto user = requireUser(token);
        if (!user) return jsonErr(401, "Требуется вход пользователя");
        int bookingId = jsonInt(body, "bookingId", 0);
        if (bookingId <= 0) return jsonErr(400, "bookingId обязателен");
        auto lease = pool_.lease();
        if (!repo::cancel(*lease, user->userId, bookingId)) {
            return jsonErr(404, "Бронь не найдена");
        }
        return jsonOk("{\"ok\":true}");
    }

    if (method == "GET" && path == "/api/bookings") {
        auto user = requireUser(token);
        if (!user) return jsonErr(401, "Требуется вход пользователя");
        auto lease = pool_.lease();
        auto list = repo::myBookings(*lease, user->userId);
        std::ostringstream oss;
        oss << "{\"bookings\":[";
        for (size_t i = 0; i < list.size(); ++i) {
            if (i) oss << ',';
            const auto& b = list[i];
            oss << "{\"id\":" << b.id
                << ",\"deskCode\":\"" << jsonEscape(b.deskCode) << "\""
                << ",\"start\":\"" << jsonEscape(b.startTime) << "\""
                << ",\"end\":\"" << jsonEscape(b.endTime) << "\""
                << ",\"status\":\"" << jsonEscape(b.status) << "\"}";
        }
        oss << "]}";
        return jsonOk(oss.str());
    }

    if (method == "GET" && path == "/api/admin/report") {
        auto user = requireUser(token);
        if (!user) return jsonErr(401, "Требуется вход");
        if (!user->isAdmin()) return jsonErr(403, "Требуются права администратора");
        auto q = parseQuery(query);
        std::string start = q.count("start") ? q["start"] : "";
        std::string end   = q.count("end")   ? q["end"]   : "";
        if (start.empty() || end.empty()) {
            return jsonErr(400, "start и end обязательны");
        }
        std::vector<int> zoneIds;
        {
            auto lease = pool_.lease();
            zoneIds = repo::allZoneIds(*lease);
        }
        int threads = std::min<int>(static_cast<int>(zoneIds.size()),
                                    std::max(1, cfg_.workerThreads));
        auto rep = parallel::reportParallel(cfg_.dbConnInfo, zoneIds, start, end, threads);
        std::ostringstream oss;
        oss << "{\"zones\":[";
        for (size_t i = 0; i < rep.size(); ++i) {
            if (i) oss << ',';
            const auto& z = rep[i];
            oss << "{\"name\":\"" << jsonEscape(z.zoneName) << "\""
                << ",\"booked\":" << z.bookedDesks
                << ",\"total\":" << z.totalDesks
                << ",\"occupancyPct\":" << z.occupancyPct
                << ",\"revenue\":" << z.revenue << "}";
        }
        oss << "]}";
        return jsonOk(oss.str());
    }

    if (method == "POST" && path == "/api/admin/desks") {
        auto user = requireUser(token);
        if (!user) return jsonErr(401, "Требуется вход");
        if (!user->isAdmin()) return jsonErr(403, "Требуются права администратора");
        int zoneId = jsonInt(body, "zoneId", 0);
        std::string code = jsonString(body, "code");
        bool mon = body.find("\"hasMonitor\":true") != std::string::npos;
        bool win = body.find("\"nearWindow\":true") != std::string::npos;
        if (zoneId <= 0 || code.empty()) {
            return jsonErr(400, "zoneId и code обязательны");
        }
        auto lease = pool_.lease();
        int id = repo::addDesk(*lease, zoneId, code, mon, win);
        return jsonOk("{\"deskId\":" + std::to_string(id) + "}");
    }

    return jsonErr(404, "Не найдено");
  } catch (const DbError& e) {
    return jsonErr(500, std::string("Ошибка БД: ") + e.what());
  } catch (const std::exception& e) {
    return jsonErr(500, std::string("Ошибка: ") + e.what());
  }
}

}  // namespace coworkdesk
