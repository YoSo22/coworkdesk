#pragma once

#include <string>

namespace coworkdesk {

// Данные авторизованного пользователя (из сессии или после логина).
struct AuthContext {
    int         userId = 0;
    std::string email;
    std::string name;
    std::string role;   // "user" | "admin"

    bool isValid() const { return userId > 0; }
    bool isAdmin() const { return role == "admin"; }
};

}  // namespace coworkdesk
