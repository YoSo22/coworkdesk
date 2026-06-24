#pragma once

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstring>
#include <string>

namespace coworkdesk {

// Минимальный синхронный TCP-клиент для текстового протокола (строки,
// разделённые '\n'). Header-only, чтобы переиспользовать в клиенте и
// бенчмарке без отдельной единицы трансляции.
class TcpClient {
public:
    TcpClient() : fd_(-1) {}
    ~TcpClient() { close(); }

    TcpClient(const TcpClient&) = delete;
    TcpClient& operator=(const TcpClient&) = delete;

    bool connect(const std::string& host, int port) {
        fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
        if (fd_ < 0) return false;

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port   = htons(static_cast<uint16_t>(port));
        if (::inet_pton(AF_INET, host.c_str(), &addr.sin_addr) <= 0) {
            close();
            return false;
        }
        if (::connect(fd_, reinterpret_cast<sockaddr*>(&addr),
                      sizeof(addr)) < 0) {
            close();
            return false;
        }
        return true;
    }

    // Отправить строку (символ '\n' добавляется автоматически).
    bool sendLine(const std::string& line) {
        std::string data = line;
        data.push_back('\n');
        size_t off = 0;
        while (off < data.size()) {
            ssize_t w = ::send(fd_, data.data() + off, data.size() - off, 0);
            if (w <= 0) return false;
            off += static_cast<size_t>(w);
        }
        return true;
    }

    // Прочитать одну строку ответа (без завершающего '\n').
    bool recvLine(std::string& out) {
        size_t pos;
        while ((pos = buffer_.find('\n')) == std::string::npos) {
            char chunk[4096];
            ssize_t n = ::recv(fd_, chunk, sizeof(chunk), 0);
            if (n <= 0) return false;
            buffer_.append(chunk, static_cast<size_t>(n));
        }
        out = buffer_.substr(0, pos);
        buffer_.erase(0, pos + 1);
        return true;
    }

    // Удобный помощник: отправить запрос и получить ответ.
    bool request(const std::string& req, std::string& resp) {
        return sendLine(req) && recvLine(resp);
    }

    bool isConnected() const { return fd_ >= 0; }

    void close() {
        if (fd_ >= 0) {
            ::close(fd_);
            fd_ = -1;
        }
    }

private:
    int         fd_;
    std::string buffer_;
};

}  // namespace coworkdesk
