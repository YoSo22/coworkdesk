#pragma once

#include <optional>
#include <string>
#include <vector>

#include "auth/session_manager.h"
#include "common/config.h"
#include "db/connection_pool.h"

namespace coworkdesk {

// Преобразует текстовый запрос протокола в ответ.
// Защищённые команды требуют session=TOKEN (выдаётся при LOGIN/REGISTER).
class RequestHandler {
public:
    RequestHandler(ConnectionPool& pool, SessionManager& sessions,
                   const Config& cfg)
        : pool_(pool), sessions_(sessions), cfg_(cfg) {}

    std::string handle(const std::string& request);

private:
    std::string cmdRegister(const std::vector<std::string>& f);
    std::string cmdLogin(const std::vector<std::string>& f);
    std::string cmdLogout(const std::vector<std::string>& f);
    std::string cmdListZones();
    std::string cmdSearch(const std::vector<std::string>& f);
    std::string cmdBook(const std::vector<std::string>& f);
    std::string cmdCancel(const std::vector<std::string>& f);
    std::string cmdMyBookings(const std::vector<std::string>& f);
    std::string cmdAddDesk(const std::vector<std::string>& f);
    std::string cmdReportOccupancy(const std::vector<std::string>& f);

    // Извлечь токен из поля вида "session=abc...".
    static std::string parseSessionField(const std::string& field);
    std::optional<AuthContext> requireUser(const std::string& token) const;
    std::optional<AuthContext> requireAdmin(const std::string& token) const;
    std::string sessionOk(const std::string& token, const AuthContext& user,
                          const std::vector<std::string>& extra = {});

    ConnectionPool&   pool_;
    SessionManager&   sessions_;
    const Config&     cfg_;
};

}  // namespace coworkdesk
