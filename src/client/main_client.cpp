#include <cstdio>
#include <iostream>
#include <string>

#include "common/config.h"
#include "common/tcp_client.h"

using coworkdesk::Config;
using coworkdesk::TcpClient;

namespace {

std::string ask(const std::string& prompt) {
    std::cout << prompt;
    std::string s;
    std::getline(std::cin, s);
    return s;
}

void sendAndPrint(TcpClient& cli, const std::string& req) {
    std::string resp;
    if (!cli.request(req, resp)) {
        std::cout << "  [нет связи с сервером]\n";
        return;
    }
    std::cout << "  -> " << resp << "\n";
}

std::string parseField(const std::string& resp, const std::string& key) {
    std::string needle = key + "=";
    auto pos = resp.find(needle);
    if (pos == std::string::npos) return {};
    pos += needle.size();
    auto endp = resp.find('|', pos);
    return resp.substr(pos, endp == std::string::npos ? std::string::npos : endp - pos);
}

void printMenu(const std::string& session, int userId, const std::string& role) {
    std::cout << "\n==== CoworkDesk ";
    if (!session.empty()) {
        std::cout << "(" << role << ", user_id=" << userId << ")";
    } else {
        std::cout << "(не вошли)";
    }
    std::cout << " ====\n"
              << " 1) Регистрация\n"
              << " 2) Вход (login)\n"
              << " 3) Выход (logout)\n"
              << " 4) Список зон\n"
              << " 5) Поиск свободных мест\n"
              << " 6) Забронировать место\n"
              << " 7) Отменить бронь\n"
              << " 8) Мои брони\n"
              << " 9) [admin] Добавить место\n"
              << "10) [admin] Отчёт о загрузке\n"
              << " 0) Произвольная команда протокола\n"
              << " q) Выход\n"
              << "Выбор: ";
}

}  // namespace

int main() {
    Config cfg = Config::load();

    TcpClient cli;
    if (!cli.connect(cfg.serverHost, cfg.serverPort)) {
        std::fprintf(stderr, "Не удалось подключиться к %s:%d\n",
                     cfg.serverHost.c_str(), cfg.serverPort);
        return 1;
    }
    std::cout << "Подключено к " << cfg.serverHost << ":" << cfg.serverPort << "\n";

    std::string session;
    int userId = -1;
    std::string role;

    for (;;) {
        printMenu(session, userId, role);
        std::string choice;
        if (!std::getline(std::cin, choice)) break;
        if (choice == "q" || choice == "Q") break;

        if (choice == "1") {
            std::string email = ask("  email: ");
            std::string name  = ask("  имя: ");
            std::string pass  = ask("  пароль: ");
            std::string resp;
            cli.request("REGISTER|" + email + "|" + name + "|" + pass, resp);
            std::cout << "  -> " << resp << "\n";
            if (resp.rfind("OK", 0) == 0) {
                session = parseField(resp, "session");
                userId  = std::stoi(parseField(resp, "user_id"));
                role    = parseField(resp, "role");
            }
        } else if (choice == "2") {
            std::string email = ask("  email: ");
            std::string pass  = ask("  пароль: ");
            std::string resp;
            cli.request("LOGIN|" + email + "|" + pass, resp);
            std::cout << "  -> " << resp << "\n";
            if (resp.rfind("OK", 0) == 0) {
                session = parseField(resp, "session");
                userId  = std::stoi(parseField(resp, "user_id"));
                role    = parseField(resp, "role");
            }
        } else if (choice == "3") {
            if (!session.empty()) {
                sendAndPrint(cli, "LOGOUT|session=" + session);
                session.clear();
                userId = -1;
                role.clear();
            }
        } else if (choice == "4") {
            sendAndPrint(cli, "LIST_ZONES");
        } else if (choice == "5") {
            std::string start = ask("  начало (YYYY-MM-DD HH:MM): ");
            std::string end   = ask("  конец  (YYYY-MM-DD HH:MM): ");
            std::string zone  = ask("  zone_id (пусто = все зоны): ");
            std::string req = "SEARCH|" + start + "|" + end;
            if (!zone.empty()) req += "|" + zone;
            sendAndPrint(cli, req);
        } else if (choice == "6") {
            if (session.empty()) { std::cout << "  сначала войдите\n"; continue; }
            std::string desk  = ask("  desk_id: ");
            std::string start = ask("  начало (YYYY-MM-DD HH:MM): ");
            std::string end   = ask("  конец  (YYYY-MM-DD HH:MM): ");
            sendAndPrint(cli, "BOOK|session=" + session + "|" + desk + "|" + start + "|" + end);
        } else if (choice == "7") {
            if (session.empty()) { std::cout << "  сначала войдите\n"; continue; }
            std::string bid = ask("  booking_id: ");
            sendAndPrint(cli, "CANCEL|session=" + session + "|" + bid);
        } else if (choice == "8") {
            if (session.empty()) { std::cout << "  сначала войдите\n"; continue; }
            sendAndPrint(cli, "MY_BOOKINGS|session=" + session);
        } else if (choice == "9") {
            if (session.empty() || role != "admin") {
                std::cout << "  требуются права администратора\n"; continue;
            }
            std::string zone = ask("  zone_id: ");
            std::string code = ask("  код места: ");
            std::string mon  = ask("  монитор? (1/0): ");
            std::string win  = ask("  у окна? (1/0): ");
            sendAndPrint(cli, "ADD_DESK|session=" + session + "|" + zone + "|" +
                              code + "|" + mon + "|" + win);
        } else if (choice == "10") {
            if (session.empty() || role != "admin") {
                std::cout << "  требуются права администратора\n"; continue;
            }
            std::string start = ask("  начало периода: ");
            std::string end   = ask("  конец периода: ");
            sendAndPrint(cli, "REPORT_OCCUPANCY|session=" + session + "|" + start + "|" + end);
        } else if (choice == "0") {
            std::string raw = ask("  команда: ");
            if (!raw.empty()) sendAndPrint(cli, raw);
        } else {
            std::cout << "  неизвестный пункт\n";
        }
    }

    std::cout << "Пока!\n";
    return 0;
}
