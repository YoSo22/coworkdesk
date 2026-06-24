#include "common/protocol.h"

namespace coworkdesk {
namespace protocol {

std::vector<std::string> split(const std::string& line) {
    std::vector<std::string> out;
    std::string cur;
    for (char ch : line) {
        if (ch == kFieldSep) {
            out.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(ch);
        }
    }
    out.push_back(cur);
    return out;
}

std::string join(const std::vector<std::string>& fields) {
    std::string out;
    for (size_t i = 0; i < fields.size(); ++i) {
        if (i) out.push_back(kFieldSep);
        out += fields[i];
    }
    return out;
}

std::string ok(const std::vector<std::string>& fields) {
    std::string out = "OK";
    for (const auto& f : fields) {
        out.push_back(kFieldSep);
        out += f;
    }
    return out;
}

std::string err(const std::string& message) {
    return std::string("ERR") + kFieldSep + message;
}

std::string trim(const std::string& s) {
    size_t end = s.size();
    while (end > 0 && (s[end - 1] == '\n' || s[end - 1] == '\r')) {
        --end;
    }
    return s.substr(0, end);
}

}  // namespace protocol
}  // namespace coworkdesk
