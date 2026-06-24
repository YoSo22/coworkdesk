#include "server/tcp_server.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "common/protocol.h"

namespace coworkdesk {

TcpServer::TcpServer(const Config& cfg, RequestHandler& handler,
                     ThreadPool& pool)
    : cfg_(cfg), handler_(handler), pool_(pool),
      listenFd_(-1), running_(false) {}

TcpServer::~TcpServer() {
    if (listenFd_ >= 0) ::close(listenFd_);
}

bool TcpServer::start() {
    listenFd_ = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listenFd_ < 0) {
        std::perror("socket");
        return false;
    }

    int opt = 1;
    ::setsockopt(listenFd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port        = htons(static_cast<uint16_t>(cfg_.serverPort));

    if (::bind(listenFd_, reinterpret_cast<sockaddr*>(&addr),
               sizeof(addr)) < 0) {
        std::perror("bind");
        return false;
    }
    if (::listen(listenFd_, 128) < 0) {
        std::perror("listen");
        return false;
    }

    std::printf("[server] слушаю порт %d, рабочих потоков: %d, пул БД: %d\n",
                cfg_.serverPort, pool_.size(), cfg_.poolSize);
    return true;
}

void TcpServer::run() {
    running_ = true;
    while (running_) {
        sockaddr_in cli{};
        socklen_t len = sizeof(cli);
        int fd = ::accept(listenFd_, reinterpret_cast<sockaddr*>(&cli), &len);
        if (fd < 0) {
            if (!running_) break;     // сокет закрыт в stop()
            continue;                 // прочие ошибки — продолжаем
        }
        // Обработку клиента отдаём в пул потоков.
        pool_.submit([this, fd]() { handleClient(fd); });
    }
}

void TcpServer::stop() {
    running_ = false;
    if (listenFd_ >= 0) {
        ::shutdown(listenFd_, SHUT_RDWR);
        ::close(listenFd_);
        listenFd_ = -1;
    }
}

void TcpServer::handleClient(int clientFd) {
    std::string buffer;
    char chunk[4096];

    for (;;) {
        ssize_t n = ::recv(clientFd, chunk, sizeof(chunk), 0);
        if (n <= 0) break;            // клиент отключился или ошибка
        buffer.append(chunk, static_cast<size_t>(n));

        // Обрабатываем все полные строки в буфере.
        size_t pos;
        while ((pos = buffer.find('\n')) != std::string::npos) {
            std::string line = protocol::trim(buffer.substr(0, pos));
            buffer.erase(0, pos + 1);
            if (line.empty()) continue;

            std::string response = handler_.handle(line);
            response.push_back('\n');

            ssize_t off = 0;
            ssize_t total = static_cast<ssize_t>(response.size());
            while (off < total) {
                ssize_t w = ::send(clientFd, response.data() + off,
                                   response.size() - off, 0);
                if (w <= 0) { off = total; break; }
                off += w;
            }
        }
    }
    ::close(clientFd);
}

}  // namespace coworkdesk
