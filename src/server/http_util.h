#pragma once

#include <string>
#include <unordered_map>

namespace coworkdesk {
namespace http {

std::unordered_map<std::string, std::string> parseQuery(const std::string& query);

// Из заголовка Cookie извлечь значение по имени.
std::string cookieValue(const std::string& cookieHeader, const char* name);

std::string urlDecode(const std::string& s);

// Простое извлечение строкового поля из JSON: "key":"value"
std::string jsonString(const std::string& json, const std::string& key);

int jsonInt(const std::string& json, const std::string& key, int fallback = 0);

std::string jsonEscape(const std::string& s);

std::string mimeType(const std::string& path);

}  // namespace http
}  // namespace coworkdesk
