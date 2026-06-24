#include "parallel/parallel_search.h"

#include <pthread.h>

#include <cstdio>

namespace coworkdesk {
namespace parallel {

std::vector<Desk> searchSequential(PgConnection& c,
                                   const std::vector<int>& zoneIds,
                                   const std::string& start,
                                   const std::string& end) {
    std::vector<Desk> out;
    for (int zoneId : zoneIds) {
        auto part = repo::searchFreeDesks(c, zoneId, start, end);
        out.insert(out.end(), part.begin(), part.end());
    }
    return out;
}

namespace {

// Аргументы одного рабочего потока поиска.
struct SearchWorkerArgs {
    const std::string*      connInfo;
    const std::vector<int>* zoneIds;
    size_t                  from;   // [from, to) — диапазон зон для потока
    size_t                  to;
    const std::string*      start;
    const std::string*      end;

    std::vector<Desk>*      shared;  // общий результат
    pthread_mutex_t*        mutex;   // защита shared
};

void* searchWorker(void* arg) {
    auto* a = static_cast<SearchWorkerArgs*>(arg);

    // Каждый поток — собственное соединение с БД.
    std::vector<Desk> local;
    try {
        PgConnection conn(*a->connInfo);
        for (size_t i = a->from; i < a->to; ++i) {
            int zoneId = (*a->zoneIds)[i];
            auto part = repo::searchFreeDesks(conn, zoneId, *a->start, *a->end);
            local.insert(local.end(), part.begin(), part.end());
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "[searchWorker] ошибка: %s\n", e.what());
    }

    // Слияние результатов под мьютексом.
    pthread_mutex_lock(a->mutex);
    a->shared->insert(a->shared->end(), local.begin(), local.end());
    pthread_mutex_unlock(a->mutex);
    return nullptr;
}

}  // namespace

std::vector<Desk> searchParallel(const std::string& connInfo,
                                 const std::vector<int>& zoneIds,
                                 const std::string& start,
                                 const std::string& end,
                                 int numThreads) {
    std::vector<Desk> result;
    if (zoneIds.empty()) return result;

    if (numThreads < 1) numThreads = 1;
    if (numThreads > static_cast<int>(zoneIds.size())) {
        numThreads = static_cast<int>(zoneIds.size());
    }

    pthread_mutex_t mutex;
    pthread_mutex_init(&mutex, nullptr);

    std::vector<pthread_t>        threads(numThreads);
    std::vector<SearchWorkerArgs> args(numThreads);

    // Статическое распределение зон по потокам (chunking).
    const size_t total = zoneIds.size();
    const size_t base  = total / numThreads;
    const size_t extra = total % numThreads;

    size_t cursor = 0;
    for (int t = 0; t < numThreads; ++t) {
        size_t count = base + (static_cast<size_t>(t) < extra ? 1 : 0);
        args[t] = SearchWorkerArgs{
            &connInfo, &zoneIds, cursor, cursor + count,
            &start, &end, &result, &mutex
        };
        cursor += count;
        pthread_create(&threads[t], nullptr, &searchWorker, &args[t]);
    }

    for (int t = 0; t < numThreads; ++t) {
        pthread_join(threads[t], nullptr);
    }

    pthread_mutex_destroy(&mutex);
    return result;
}

}  // namespace parallel
}  // namespace coworkdesk
