#pragma once

#include <cstdlib>
#include <string>

namespace coworkdesk {

// Централизованная конфигурация. Значения берутся из переменных окружения,
// иначе используются разумные значения по умолчанию.
struct Config {
    std::string dbConnInfo;   // строка подключения libpq
    std::string serverHost;   // адрес для клиента/бенчмарка
    int         serverPort;   // TCP-порт сервера
    int         httpPort;     // HTTP-порт веб-интерфейса
    int         workerThreads;// размер пула обработчиков запросов
    int         poolSize;     // число соединений с PostgreSQL в пуле
    int         sessionTtlSec;// время жизни сессии (сек), cookie Max-Age
    std::string webRoot;      // каталог со статикой

    static std::string env(const char* key, const std::string& fallback) {
        const char* v = std::getenv(key);
        return (v && *v) ? std::string(v) : fallback;
    }

    static int envInt(const char* key, int fallback) {
        const char* v = std::getenv(key);
        if (!v || !*v) return fallback;
        try {
            return std::stoi(v);
        } catch (...) {
            return fallback;
        }
    }

    static Config load() {
        Config c;
        c.dbConnInfo = env("COWORKDESK_DB",
            "host=localhost port=5432 dbname=coworkdesk "
            "user=coworker password=coworkpass");
        c.serverHost    = env("COWORKDESK_HOST", "127.0.0.1");
        c.serverPort    = envInt("COWORKDESK_PORT", 5555);
        c.httpPort      = envInt("COWORKDESK_HTTP_PORT", 8080);
        c.workerThreads = envInt("COWORKDESK_THREADS", 8);
        c.poolSize      = envInt("COWORKDESK_POOL", 8);
        c.sessionTtlSec = envInt("COWORKDESK_SESSION_TTL", 604800);
        c.webRoot       = env("COWORKDESK_WEB_ROOT", "web");
        return c;
    }
};

}  // namespace coworkdesk
