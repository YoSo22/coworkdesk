#include "server/http_util.h"

#include <cctype>
#include <sstream>

namespace coworkdesk {
namespace http {

std::unordered_map<std::string, std::string> parseQuery(const std::string& query) {
    std::unordered_map<std::string, std::string> out;
    std::string key, val;
    enum { K, V } st = K;
    for (char ch : query) {
        if (ch == '&') {
            if (!key.empty()) out[key] = urlDecode(val);
            key.clear(); val.clear(); st = K;
        } else if (ch == '=' && st == K) {
            st = V;
        } else if (st == K) key.push_back(ch);
        else val.push_back(ch);
    }
    if (!key.empty()) out[key] = urlDecode(val);
    return out;
}

std::string cookieValue(const std::string& cookieHeader, const char* name) {
    std::string needle = std::string(name) + "=";
    auto pos = cookieHeader.find(needle);
    if (pos == std::string::npos) return {};
    pos += needle.size();
    auto end = cookieHeader.find(';', pos);
    return cookieHeader.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
}

std::string urlDecode(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            auto hex = s.substr(i + 1, 2);
            char* end = nullptr;
            long v = std::strtol(hex.c_str(), &end, 16);
            if (end && *end == '\0') { out.push_back(static_cast<char>(v)); i += 2; continue; }
        }
        if (s[i] == '+') { out.push_back(' '); continue; }
        out.push_back(s[i]);
    }
    return out;
}

std::string jsonString(const std::string& json, const std::string& key) {
    std::string needle = "\"" + key + "\"";
    auto pos = json.find(needle);
    if (pos == std::string::npos) return {};
    pos = json.find(':', pos);
    if (pos == std::string::npos) return {};
    pos = json.find('"', pos);
    if (pos == std::string::npos) return {};
    auto end = json.find('"', pos + 1);
    if (end == std::string::npos) return {};
    return json.substr(pos + 1, end - pos - 1);
}

int jsonInt(const std::string& json, const std::string& key, int fallback) {
    std::string needle = "\"" + key + "\"";
    auto pos = json.find(needle);
    if (pos == std::string::npos) return fallback;
    pos = json.find(':', pos);
    if (pos == std::string::npos) return fallback;
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
    try { return std::stoi(json.substr(pos)); } catch (...) { return fallback; }
}

std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char ch : s) {
        switch (ch) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            default: out.push_back(ch);
        }
    }
    return out;
}

std::string mimeType(const std::string& path) {
    if (path.size() >= 5 && path.substr(path.size() - 5) == ".html") return "text/html; charset=utf-8";
    if (path.size() >= 4 && path.substr(path.size() - 4) == ".css")  return "text/css; charset=utf-8";
    if (path.size() >= 3 && path.substr(path.size() - 3) == ".js")   return "application/javascript; charset=utf-8";
    if (path.size() >= 4 && path.substr(path.size() - 4) == ".ico")  return "image/x-icon";
    return "application/octet-stream";
}

}  // namespace http
}  // namespace coworkdesk
