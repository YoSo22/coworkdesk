#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <unordered_map>

#include <pthread.h>

#include "auth/auth_context.h"

namespace coworkdesk {

// Потокобезопасное хранилище сессий в памяти.
// Токен выдаётся при LOGIN/REGISTER и передаётся в cookie или TCP-протоколе.
class SessionManager {
public:
    explicit SessionManager(int ttlSeconds = 604800);  // 7 суток по умолчанию
    ~SessionManager();

    SessionManager(const SessionManager&) = delete;
    SessionManager& operator=(const SessionManager&) = delete;

    // Создать сессию, вернуть токен.
    std::string create(const AuthContext& user);

    // Найти сессию по токену (продлевает TTL при успехе).
    std::optional<AuthContext> resolve(const std::string& token);

    // Удалить сессию (logout).
    void revoke(const std::string& token);

    // Имя cookie для HTTP.
    static constexpr const char* kCookieName = "coworkdesk_session";

private:
    struct Entry {
        AuthContext user;
        std::chrono::steady_clock::time_point expiresAt;
    };

    std::string generateToken();
    void purgeExpiredLocked();

    std::unordered_map<std::string, Entry> sessions_;
    int ttlSeconds_;
    pthread_mutex_t mutex_;
};

}  // namespace coworkdesk
