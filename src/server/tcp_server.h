#pragma once

#include <atomic>

#include "common/config.h"
#include "parallel/thread_pool.h"
#include "server/request_handler.h"

namespace coworkdesk {

// Простой TCP-сервер. Главный поток принимает подключения (accept) и
// передаёт каждое в пул потоков (pthread), где обрабатываются запросы
// клиента до его отключения.
class TcpServer {
public:
    TcpServer(const Config& cfg, RequestHandler& handler, ThreadPool& pool);
    ~TcpServer();

    // Создать сокет, bind + listen. Возвращает false при ошибке.
    bool start();

    // Цикл приёма подключений; блокирует до вызова stop().
    void run();

    // Остановить сервер (можно вызывать из обработчика сигнала).
    void stop();

private:
    void handleClient(int clientFd);

    const Config&    cfg_;
    RequestHandler&  handler_;
    ThreadPool&      pool_;
    int              listenFd_;
    std::atomic<bool> running_;
};

}  // namespace coworkdesk
