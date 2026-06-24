#pragma once

#include <optional>
#include <string>

#include "auth/auth_context.h"
#include "auth/session_manager.h"
#include "common/config.h"
#include "db/connection_pool.h"

namespace coworkdesk {

// REST API для веб-интерфейса. Авторизация через cookie coworkdesk_session.
class WebApi {
public:
    struct Response {
        int         status = 200;
        std::string contentType = "application/json; charset=utf-8";
        std::string body;
        std::string setCookie;   // полная строка Set-Cookie
        bool        clearCookie = false;
    };

    WebApi(ConnectionPool& pool, SessionManager& sessions, const Config& cfg);

    Response handle(const std::string& method, const std::string& path,
                    const std::string& query, const std::string& body,
                    const std::string& cookieHeader);

private:
    Response jsonOk(const std::string& jsonBody);
    Response jsonErr(int status, const std::string& message);
    Response cookieSession(const std::string& token, const AuthContext& user);
    std::string sessionToken(const std::string& cookieHeader) const;
    std::optional<AuthContext> requireUser(const std::string& token) const;
    std::optional<AuthContext> requireAdmin(const std::string& token) const;
    std::string makeSessionCookie(const std::string& token) const;

    ConnectionPool&   pool_;
    SessionManager&   sessions_;
    const Config&     cfg_;
};

}  // namespace coworkdesk
