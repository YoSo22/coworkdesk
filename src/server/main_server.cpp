#include <csignal>
#include <cstdio>
#include <exception>
#include <pthread.h>

#include "auth/session_manager.h"
#include "common/config.h"
#include "db/connection_pool.h"
#include "parallel/thread_pool.h"
#include "server/http_server.h"
#include "server/request_handler.h"
#include "server/tcp_server.h"
#include "server/web_api.h"

namespace {
coworkdesk::TcpServer* g_tcp  = nullptr;
coworkdesk::HttpServer* g_http = nullptr;

void onSignal(int) {
    if (g_tcp)  g_tcp->stop();
    if (g_http) g_http->stop();
}

void* httpThreadMain(void* arg) {
    static_cast<coworkdesk::HttpServer*>(arg)->run();
    return nullptr;
}
}  // namespace

int main() {
    using namespace coworkdesk;

    Config cfg = Config::load();

    try {
        ConnectionPool pool(cfg.dbConnInfo, cfg.poolSize);
        SessionManager sessions(cfg.sessionTtlSec);
        ThreadPool threads(cfg.workerThreads);

        RequestHandler handler(pool, sessions, cfg);
        WebApi webApi(pool, sessions, cfg);

        TcpServer tcp(cfg, handler, threads);
        HttpServer http(cfg, webApi, threads);

        if (!tcp.start() || !http.start()) {
            std::fprintf(stderr, "[server] не удалось запуститься\n");
            return 1;
        }

        g_tcp  = &tcp;
        g_http = &http;
        std::signal(SIGINT,  onSignal);
        std::signal(SIGTERM, onSignal);

        pthread_t httpThread;
        pthread_create(&httpThread, nullptr, &httpThreadMain, &http);

        tcp.run();  // блокирует главный поток (TCP API)

        http.stop();
        pthread_join(httpThread, nullptr);

        std::printf("\n[server] остановка...\n");
        threads.shutdown();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "[server] фатальная ошибка: %s\n", e.what());
        return 1;
    }
    return 0;
}
