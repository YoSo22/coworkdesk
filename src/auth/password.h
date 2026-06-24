#pragma once

#include <string>

namespace coworkdesk {
namespace auth {

// Хеш пароля: $sha256$<salt_hex>$<hash_hex>
std::string hashPassword(const std::string& password);
bool verifyPassword(const std::string& password, const std::string& storedHash);

}  // namespace auth
}  // namespace coworkdesk
