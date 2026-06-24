#include "auth/session_manager.h"

#include <array>
#include <cstdio>
#include <fstream>
#include <random>

namespace coworkdesk {

SessionManager::SessionManager(int ttlSeconds)
    : ttlSeconds_(ttlSeconds > 0 ? ttlSeconds : 604800) {
    pthread_mutex_init(&mutex_, nullptr);
}

SessionManager::~SessionManager() {
    pthread_mutex_destroy(&mutex_);
}

std::string SessionManager::generateToken() {
    std::array<uint8_t, 32> buf{};
    std::ifstream urandom("/dev/urandom", std::ios::binary);
    if (urandom) {
        urandom.read(reinterpret_cast<char*>(buf.data()), buf.size());
    } else {
        std::random_device rd;
        for (auto& b : buf) b = static_cast<uint8_t>(rd());
    }
    static const char* hex = "0123456789abcdef";
    std::string out(64, '\0');
    for (size_t i = 0; i < buf.size(); ++i) {
        out[i * 2]     = hex[buf[i] >> 4];
        out[i * 2 + 1] = hex[buf[i] & 0x0f];
    }
    return out;
}

void SessionManager::purgeExpiredLocked() {
    auto now = std::chrono::steady_clock::now();
    for (auto it = sessions_.begin(); it != sessions_.end(); ) {
        if (it->second.expiresAt <= now) it = sessions_.erase(it);
        else ++it;
    }
}

std::string SessionManager::create(const AuthContext& user) {
    pthread_mutex_lock(&mutex_);
    purgeExpiredLocked();
    std::string token = generateToken();
    Entry e;
    e.user = user;
    e.expiresAt = std::chrono::steady_clock::now() +
                  std::chrono::seconds(ttlSeconds_);
    sessions_[token] = e;
    pthread_mutex_unlock(&mutex_);
    return token;
}

std::optional<AuthContext> SessionManager::resolve(const std::string& token) {
    if (token.empty()) return std::nullopt;
    pthread_mutex_lock(&mutex_);
    purgeExpiredLocked();
    auto it = sessions_.find(token);
    if (it == sessions_.end()) {
        pthread_mutex_unlock(&mutex_);
        return std::nullopt;
    }
    if (it->second.expiresAt <= std::chrono::steady_clock::now()) {
        sessions_.erase(it);
        pthread_mutex_unlock(&mutex_);
        return std::nullopt;
    }
    // Продлеваем сессию при активности (скользящее окно).
    it->second.expiresAt = std::chrono::steady_clock::now() +
                           std::chrono::seconds(ttlSeconds_);
    AuthContext user = it->second.user;
    pthread_mutex_unlock(&mutex_);
    return user;
}

void SessionManager::revoke(const std::string& token) {
    if (token.empty()) return;
    pthread_mutex_lock(&mutex_);
    sessions_.erase(token);
    pthread_mutex_unlock(&mutex_);
}

}  // namespace coworkdesk
