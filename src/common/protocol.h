#pragma once

#include <string>
#include <vector>

namespace coworkdesk {

// Текстовый протокол поверх TCP. Одна команда — одна строка, поля разделены
// символом '|', строка завершается '\n'.
//
//   Запрос:  CMD|arg1|arg2|...
//   Ответ:   OK|data...   либо   ERR|сообщение
//
// Поля не могут содержать '|' и '\n' (для учебного проекта этого достаточно).
namespace protocol {

constexpr char kFieldSep = '|';

// Разбить строку на поля по разделителю.
std::vector<std::string> split(const std::string& line);

// Склеить поля в строку через разделитель.
std::string join(const std::vector<std::string>& fields);

// Сформировать успешный ответ: "OK" + поля.
std::string ok(const std::vector<std::string>& fields = {});

// Сформировать ответ об ошибке: "ERR|message".
std::string err(const std::string& message);

// Убрать завершающие \r и \n.
std::string trim(const std::string& s);

}  // namespace protocol
}  // namespace coworkdesk
