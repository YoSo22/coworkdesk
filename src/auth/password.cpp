#include "auth/password.h"

#include <iomanip>
#include <openssl/sha.h>
#include <random>
#include <sstream>
#include <fstream>

namespace coworkdesk {
namespace auth {
namespace {

std::string toHex(const unsigned char* data, size_t len) {
    std::ostringstream oss;
    for (size_t i = 0; i < len; ++i) {
        oss << std::hex << std::setw(2) << std::setfill('0')
            << static_cast<int>(data[i]);
    }
    return oss.str();
}

std::string sha256Hex(const std::string& input) {
    unsigned char hash[SHA256_DIGEST_LENGTH];
    SHA256(reinterpret_cast<const unsigned char*>(input.data()),
           input.size(), hash);
    return toHex(hash, SHA256_DIGEST_LENGTH);
}

std::string randomSaltHex(size_t bytes = 16) {
    std::string out(bytes * 2, '0');
    std::ifstream urandom("/dev/urandom", std::ios::binary);
    if (urandom) {
        std::string raw(bytes, '\0');
        urandom.read(raw.data(), static_cast<std::streamsize>(bytes));
        static const char* hex = "0123456789abcdef";
        for (size_t i = 0; i < bytes; ++i) {
            out[i * 2]     = hex[static_cast<unsigned char>(raw[i]) >> 4];
            out[i * 2 + 1] = hex[static_cast<unsigned char>(raw[i]) & 0x0f];
        }
        return out;
    }
    std::random_device rd;
    static const char* hex = "0123456789abcdef";
    for (size_t i = 0; i < bytes; ++i) {
        auto b = static_cast<unsigned char>(rd());
        out[i * 2]     = hex[b >> 4];
        out[i * 2 + 1] = hex[b & 0x0f];
    }
    return out;
}

}  // namespace

std::string hashPassword(const std::string& password) {
    std::string salt = randomSaltHex();
    std::string hash = sha256Hex(salt + password);
    return "$sha256$" + salt + "$" + hash;
}

bool verifyPassword(const std::string& password, const std::string& storedHash) {
    const std::string prefix = "$sha256$";
    if (storedHash.rfind(prefix, 0) != 0) return false;
    auto delim = storedHash.find('$', prefix.size());
    if (delim == std::string::npos) return false;
    std::string salt = storedHash.substr(prefix.size(), delim - prefix.size());
    std::string expected = storedHash.substr(delim + 1);
    std::string actual = sha256Hex(salt + password);
    return actual == expected;
}

}  // namespace auth
}  // namespace coworkdesk
