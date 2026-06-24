#include "server/http_server.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cctype>
#include <cstdio>
#include <fstream>
#include <sstream>

#include "auth/session_manager.h"
#include "server/http_util.h"

namespace coworkdesk {

HttpServer::HttpServer(const Config& cfg, WebApi& api, ThreadPool& pool)
    : cfg_(cfg), api_(api), pool_(pool), listenFd_(-1), running_(false) {}

HttpServer::~HttpServer() {
    if (listenFd_ >= 0) ::close(listenFd_);
}

bool HttpServer::start() {
    listenFd_ = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listenFd_ < 0) { std::perror("http socket"); return false; }

    int opt = 1;
    ::setsockopt(listenFd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port        = htons(static_cast<uint16_t>(cfg_.httpPort));

    if (::bind(listenFd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        std::perror("http bind");
        return false;
    }
    if (::listen(listenFd_, 128) < 0) {
        std::perror("http listen");
        return false;
    }

    std::printf("[http] веб-интерфейс http://127.0.0.1:%d\n", cfg_.httpPort);
    return true;
}

void HttpServer::run() {
    running_ = true;
    while (running_) {
        sockaddr_in cli{};
        socklen_t len = sizeof(cli);
        int fd = ::accept(listenFd_, reinterpret_cast<sockaddr*>(&cli), &len);
        if (fd < 0) {
            if (!running_) break;
            continue;
        }
        pool_.submit([this, fd]() { handleClient(fd); });
    }
}

void HttpServer::stop() {
    running_ = false;
    if (listenFd_ >= 0) {
        ::shutdown(listenFd_, SHUT_RDWR);
        ::close(listenFd_);
        listenFd_ = -1;
    }
}

bool HttpServer::readRequest(int fd, HttpRequest& out) {
    std::string raw;
    char buf[4096];
    while (raw.find("\r\n\r\n") == std::string::npos) {
        ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) return false;
        raw.append(buf, static_cast<size_t>(n));
        if (raw.size() > 1024 * 1024) return false;
    }

    auto hdrEnd = raw.find("\r\n\r\n");
    std::string headers = raw.substr(0, hdrEnd);
    std::string rest    = raw.substr(hdrEnd + 4);

    auto lineEnd = headers.find("\r\n");
    std::string line = headers.substr(0, lineEnd);
    std::istringstream iss(line);
    std::string target;
    iss >> out.method >> target;
    if (out.method.empty() || target.empty()) return false;

    auto qpos = target.find('?');
    out.path  = (qpos == std::string::npos) ? target : target.substr(0, qpos);
    out.query = (qpos == std::string::npos) ? "" : target.substr(qpos + 1);

    size_t contentLength = 0;
    size_t pos = lineEnd + 2;
    while (pos <= headers.size()) {
        auto e = headers.find("\r\n", pos);
        std::string hline;
        if (e == std::string::npos) {
            hline = headers.substr(pos);
            pos = headers.size() + 1;
        } else {
            hline = headers.substr(pos, e - pos);
            pos = e + 2;
        }
        if (hline.empty()) continue;
        auto colon = hline.find(':');
        if (colon == std::string::npos) continue;
        std::string key = hline.substr(0, colon);
        std::string val = hline.substr(colon + 1);
        while (!val.empty() && val[0] == ' ') val.erase(0, 1);
        for (char& ch : key) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (key == "cookie") out.cookie = val;
        if (key == "content-length") contentLength = static_cast<size_t>(std::stoul(val));
    }

    while (rest.size() < contentLength) {
        ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) return false;
        rest.append(buf, static_cast<size_t>(n));
    }
    if (contentLength > 0) out.body = rest.substr(0, contentLength);
    return true;
}

void HttpServer::writeResponse(int fd, const WebApi::Response& resp) {
    const char* statusText = "OK";
    if (resp.status == 401) statusText = "Unauthorized";
    else if (resp.status == 403) statusText = "Forbidden";
    else if (resp.status == 404) statusText = "Not Found";
    else if (resp.status == 409) statusText = "Conflict";
    else if (resp.status >= 400) statusText = "Error";

    std::ostringstream hdr;
    hdr << "HTTP/1.1 " << resp.status << " " << statusText << "\r\n"
        << "Content-Type: " << resp.contentType << "\r\n"
        << "Content-Length: " << resp.body.size() << "\r\n"
        << "Connection: close\r\n";
    if (!resp.setCookie.empty()) {
        hdr << "Set-Cookie: " << resp.setCookie << "\r\n";
    }
    if (resp.clearCookie) {
        hdr << "Set-Cookie: " << SessionManager::kCookieName
            << "=; Path=/; HttpOnly; Max-Age=0; SameSite=Lax\r\n";
    }
    hdr << "\r\n";
    std::string packet = hdr.str() + resp.body;
    size_t off = 0;
    while (off < packet.size()) {
        ssize_t w = ::send(fd, packet.data() + off, packet.size() - off, 0);
        if (w <= 0) break;
        off += static_cast<size_t>(w);
    }
}

void HttpServer::serveStatic(int fd, const std::string& path) {
    std::string rel = path;
    if (rel == "/" || rel.empty()) rel = "/index.html";
    if (rel.find("..") != std::string::npos) {
        writeResponse(fd, {403, "text/plain", "Forbidden", {}, false});
        return;
    }

    std::string filePath = cfg_.webRoot + rel;
    std::ifstream in(filePath, std::ios::binary);
    if (!in) {
        writeResponse(fd, {404, "text/plain", "Not found", {}, false});
        return;
    }
    std::ostringstream body;
    body << in.rdbuf();
    WebApi::Response resp;
    resp.status = 200;
    resp.contentType = http::mimeType(rel);
    resp.body = body.str();
    writeResponse(fd, resp);
}

void HttpServer::handleClient(int clientFd) {
    HttpRequest req;
    if (!readRequest(clientFd, req)) {
        ::close(clientFd);
        return;
    }

    if (req.path.rfind("/api/", 0) == 0) {
        writeResponse(clientFd, api_.handle(req.method, req.path,
                                            req.query, req.body, req.cookie));
    } else {
        serveStatic(clientFd, req.path);
    }
    ::close(clientFd);
}

}  // namespace coworkdesk
