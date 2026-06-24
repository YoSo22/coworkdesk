#pragma once

#include <atomic>
#include <string>

#include "common/config.h"
#include "parallel/thread_pool.h"
#include "server/web_api.h"

namespace coworkdesk {

// Минимальный HTTP/1.1 сервер: статика из web/ + REST /api/*
class HttpServer {
public:
    HttpServer(const Config& cfg, WebApi& api, ThreadPool& pool);
    ~HttpServer();

    bool start();
    void run();
    void stop();

private:
    struct HttpRequest {
        std::string method;
        std::string path;
        std::string query;
        std::string body;
        std::string cookie;
    };

    bool readRequest(int fd, HttpRequest& out);
    void writeResponse(int fd, const WebApi::Response& resp);
    void serveStatic(int fd, const std::string& path);
    void handleClient(int clientFd);

    const Config&   cfg_;
    WebApi&         api_;
    ThreadPool&     pool_;
    int             listenFd_;
    std::atomic<bool> running_;
};

}  // namespace coworkdesk
