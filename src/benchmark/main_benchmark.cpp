// Нагрузочный бенчмарк CoworkDesk.
//
// Режимы:
//   search  [reps] [threadsCSV]  — параллельный vs последовательный поиск (к БД)
//   report  [reps] [threadsCSV]  — параллельный vs последовательный отчёт (к БД)
//   load    [clients] [perClient]— параллельные клиенты к серверу (throughput)
//   race    [deskId] [attempts]  — конкурентная бронь одного места (корректность)
//
// Примеры:
//   ./coworkdesk_bench search 200 1,2,4,8
//   ./coworkdesk_bench load 50 20
//   ./coworkdesk_bench race 1 30

#include <pthread.h>

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>
#include <vector>

#include "common/config.h"
#include "common/tcp_client.h"
#include "common/timer.h"
#include "db/connection.h"
#include "db/repository.h"
#include "parallel/parallel_report.h"
#include "parallel/parallel_search.h"

using namespace coworkdesk;

namespace {

std::vector<int> parseThreadList(const std::string& csv) {
    std::vector<int> out;
    std::string cur;
    for (char ch : csv) {
        if (ch == ',') { if (!cur.empty()) out.push_back(std::stoi(cur)); cur.clear(); }
        else cur.push_back(ch);
    }
    if (!cur.empty()) out.push_back(std::stoi(cur));
    if (out.empty()) out = {1, 2, 4, 8};
    return out;
}

std::string fmtTs(time_t t) {
    char buf[32];
    struct tm tmv;
    localtime_r(&t, &tmv);
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &tmv);
    return buf;
}

// Построить список зон, повторённый reps раз — чтобы суммарной работы хватило
// для наглядной демонстрации параллельного ускорения.
std::vector<int> buildWorkload(PgConnection& c, int reps) {
    auto base = repo::allZoneIds(c);
    std::vector<int> work;
    work.reserve(base.size() * reps);
    for (int r = 0; r < reps; ++r)
        work.insert(work.end(), base.begin(), base.end());
    return work;
}

// --- search / report (прямое сравнение к БД) ------------------------------

void benchSearch(const Config& cfg, int reps, const std::vector<int>& threadList) {
    PgConnection conn(cfg.dbConnInfo);
    auto work = buildWorkload(conn, reps);

    time_t now = std::time(nullptr);
    std::string start = fmtTs(now + 3600);
    std::string end   = fmtTs(now + 3600 * 5);

    std::printf("\n=== SEARCH: %zu запросов доступности ===\n", work.size());

    Timer t;
    auto seq = parallel::searchSequential(conn, work, start, end);
    double seqMs = t.elapsedMs();
    std::printf("%-14s | %8.1f ms | найдено %zu | speedup %5.2fx\n",
                "sequential", seqMs, seq.size(), 1.0);

    for (int n : threadList) {
        Timer tp;
        auto par = parallel::searchParallel(cfg.dbConnInfo, work, start, end, n);
        double ms = tp.elapsedMs();
        std::printf("parallel x%-4d | %8.1f ms | найдено %zu | speedup %5.2fx\n",
                    n, ms, par.size(), seqMs / (ms > 0 ? ms : 1));
    }
}

void benchReport(const Config& cfg, int reps, const std::vector<int>& threadList) {
    PgConnection conn(cfg.dbConnInfo);
    auto work = buildWorkload(conn, reps);

    time_t now = std::time(nullptr);
    std::string start = fmtTs(now - 3600 * 24 * 30);
    std::string end   = fmtTs(now + 3600 * 24 * 30);

    std::printf("\n=== REPORT: %zu расчётов загрузки зон ===\n", work.size());

    Timer t;
    auto seq = parallel::reportSequential(conn, work, start, end);
    double seqMs = t.elapsedMs();
    std::printf("%-14s | %8.1f ms | строк %zu | speedup %5.2fx\n",
                "sequential", seqMs, seq.size(), 1.0);

    for (int n : threadList) {
        Timer tp;
        auto par = parallel::reportParallel(cfg.dbConnInfo, work, start, end, n);
        double ms = tp.elapsedMs();
        std::printf("parallel x%-4d | %8.1f ms | строк %zu | speedup %5.2fx\n",
                    n, ms, par.size(), seqMs / (ms > 0 ? ms : 1));
    }
}

// --- load (параллельные клиенты к серверу) --------------------------------

struct LoadArgs {
    const Config* cfg;
    int           requests;
    std::string   start;
    std::string   end;
    // результаты
    long          ok;
    double        totalMs;
};

void* loadWorker(void* arg) {
    auto* a = static_cast<LoadArgs*>(arg);
    a->ok = 0;
    a->totalMs = 0.0;

    TcpClient cli;
    if (!cli.connect(a->cfg->serverHost, a->cfg->serverPort)) return nullptr;

    std::string req = "SEARCH|" + a->start + "|" + a->end;
    for (int i = 0; i < a->requests; ++i) {
        Timer t;
        std::string resp;
        if (cli.request(req, resp)) {
            a->totalMs += t.elapsedMs();
            if (resp.rfind("OK", 0) == 0) a->ok++;
        }
    }
    return nullptr;
}

void benchLoad(const Config& cfg, int clients, int perClient) {
    time_t now = std::time(nullptr);
    std::string start = fmtTs(now + 3600);
    std::string end   = fmtTs(now + 3600 * 5);

    std::printf("\n=== LOAD: %d клиентов x %d запросов SEARCH ===\n",
                clients, perClient);

    std::vector<pthread_t> threads(clients);
    std::vector<LoadArgs>  args(clients);

    Timer wall;
    for (int i = 0; i < clients; ++i) {
        args[i] = LoadArgs{&cfg, perClient, start, end, 0, 0.0};
        pthread_create(&threads[i], nullptr, &loadWorker, &args[i]);
    }
    long totalOk = 0;
    double sumLatency = 0.0;
    long totalReq = 0;
    for (int i = 0; i < clients; ++i) {
        pthread_join(threads[i], nullptr);
        totalOk    += args[i].ok;
        sumLatency += args[i].totalMs;
        totalReq   += args[i].ok;
    }
    double wallMs = wall.elapsedMs();

    std::printf("успешных запросов : %ld\n", totalOk);
    std::printf("общее время       : %.1f ms\n", wallMs);
    std::printf("throughput        : %.1f запросов/сек\n",
                totalReq > 0 ? (totalReq * 1000.0 / wallMs) : 0.0);
    std::printf("средняя задержка  : %.2f ms\n",
                totalReq > 0 ? (sumLatency / totalReq) : 0.0);
}

// --- race (конкурентная бронь одного места) -------------------------------

struct RaceArgs {
    const Config* cfg;
    std::string   session;
    int           deskId;
    std::string   start;
    std::string   end;
    int           result;
};

std::string parseProtoField(const std::string& resp, const std::string& key) {
    std::string needle = key + "=";
    auto pos = resp.find(needle);
    if (pos == std::string::npos) return {};
    pos += needle.size();
    auto endp = resp.find('|', pos);
    return resp.substr(pos, endp == std::string::npos ? std::string::npos : endp - pos);
}

void* raceWorker(void* arg) {
    auto* a = static_cast<RaceArgs*>(arg);
    a->result = -1;

    TcpClient cli;
    if (!cli.connect(a->cfg->serverHost, a->cfg->serverPort)) return nullptr;

    std::string req = "BOOK|session=" + a->session + "|" +
                      std::to_string(a->deskId) + "|" + a->start + "|" + a->end;
    std::string resp;
    if (cli.request(req, resp)) {
        a->result = (resp.rfind("OK", 0) == 0) ? 1 : 0;
    }
    return nullptr;
}

void benchRace(const Config& cfg, int deskId, int attempts) {
    std::string session;
    {
        TcpClient cli;
        if (!cli.connect(cfg.serverHost, cfg.serverPort)) {
            std::fprintf(stderr, "Нет связи с сервером\n");
            return;
        }
        std::string resp;
        cli.request("REGISTER|bench@coworkdesk.local|Bench|bench123", resp);
        if (resp.rfind("OK", 0) != 0) {
            cli.request("LOGIN|bench@coworkdesk.local|bench123", resp);
        }
        session = parseProtoField(resp, "session");
    }
    if (session.empty()) {
        std::fprintf(stderr, "Не удалось получить session\n");
        return;
    }

    // Уникальный слот для этого запуска (чтобы повторные прогоны не мешали).
    time_t now = std::time(nullptr);
    std::string start = fmtTs(now + 3600 * 24);     // завтра в это же время
    std::string end   = fmtTs(now + 3600 * 24 + 3600);

    std::printf("\n=== RACE: %d одновременных попыток забронировать desk_id=%d ===\n",
                attempts, deskId);
    std::printf("слот: %s .. %s\n", start.c_str(), end.c_str());

    std::vector<pthread_t> threads(attempts);
    std::vector<RaceArgs>  args(attempts);
    for (int i = 0; i < attempts; ++i) {
        args[i] = RaceArgs{&cfg, session, deskId, start, end, -1};
        pthread_create(&threads[i], nullptr, &raceWorker, &args[i]);
    }

    int ok = 0, busy = 0, errs = 0;
    for (int i = 0; i < attempts; ++i) {
        pthread_join(threads[i], nullptr);
        if (args[i].result == 1) ok++;
        else if (args[i].result == 0) busy++;
        else errs++;
    }
    std::printf("успешная бронь : %d (ожидается 1)\n", ok);
    std::printf("место занято   : %d\n", busy);
    std::printf("ошибки связи   : %d\n", errs);
    std::printf("ИТОГ: %s\n", ok == 1 ? "OK — двойной брони нет"
                                       : "ВНИМАНИЕ — нарушение!");
}

void usage() {
    std::printf(
        "Использование:\n"
        "  coworkdesk_bench search [reps=200] [threads=1,2,4,8]\n"
        "  coworkdesk_bench report [reps=200] [threads=1,2,4,8]\n"
        "  coworkdesk_bench load   [clients=50] [perClient=20]\n"
        "  coworkdesk_bench race   [deskId=1] [attempts=30]\n");
}

}  // namespace

int main(int argc, char** argv) {
    Config cfg = Config::load();
    if (argc < 2) { usage(); return 1; }

    std::string mode = argv[1];
    try {
        if (mode == "search") {
            int reps = argc > 2 ? std::stoi(argv[2]) : 200;
            auto tl  = parseThreadList(argc > 3 ? argv[3] : "1,2,4,8");
            benchSearch(cfg, reps, tl);
        } else if (mode == "report") {
            int reps = argc > 2 ? std::stoi(argv[2]) : 200;
            auto tl  = parseThreadList(argc > 3 ? argv[3] : "1,2,4,8");
            benchReport(cfg, reps, tl);
        } else if (mode == "load") {
            int clients   = argc > 2 ? std::stoi(argv[2]) : 50;
            int perClient = argc > 3 ? std::stoi(argv[3]) : 20;
            benchLoad(cfg, clients, perClient);
        } else if (mode == "race") {
            int deskId   = argc > 2 ? std::stoi(argv[2]) : 1;
            int attempts = argc > 3 ? std::stoi(argv[3]) : 30;
            benchRace(cfg, deskId, attempts);
        } else {
            usage();
            return 1;
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Ошибка: %s\n", e.what());
        return 1;
    }
    return 0;
}
