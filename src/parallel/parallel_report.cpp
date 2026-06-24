#include "parallel/parallel_report.h"

#include <pthread.h>

#include <cstdio>

namespace coworkdesk {
namespace parallel {

std::vector<ZoneOccupancy> reportSequential(PgConnection& c,
                                            const std::vector<int>& zoneIds,
                                            const std::string& start,
                                            const std::string& end) {
    std::vector<ZoneOccupancy> out;
    out.reserve(zoneIds.size());
    for (int zoneId : zoneIds) {
        out.push_back(repo::occupancyForZone(c, zoneId, start, end));
    }
    return out;
}

namespace {

struct ReportWorkerArgs {
    const std::string*      connInfo;
    const std::vector<int>* zoneIds;
    size_t                  from;
    size_t                  to;
    const std::string*      start;
    const std::string*      end;

    // Каждый поток пишет в свой непересекающийся диапазон индексов,
    // поэтому мьютекс не нужен (разделение данных без гонок).
    std::vector<ZoneOccupancy>* out;
};

void* reportWorker(void* arg) {
    auto* a = static_cast<ReportWorkerArgs*>(arg);
    try {
        PgConnection conn(*a->connInfo);
        for (size_t i = a->from; i < a->to; ++i) {
            int zoneId = (*a->zoneIds)[i];
            (*a->out)[i] = repo::occupancyForZone(conn, zoneId,
                                                  *a->start, *a->end);
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "[reportWorker] ошибка: %s\n", e.what());
    }
    return nullptr;
}

}  // namespace

std::vector<ZoneOccupancy> reportParallel(const std::string& connInfo,
                                          const std::vector<int>& zoneIds,
                                          const std::string& start,
                                          const std::string& end,
                                          int numThreads) {
    std::vector<ZoneOccupancy> result(zoneIds.size());
    if (zoneIds.empty()) return result;

    if (numThreads < 1) numThreads = 1;
    if (numThreads > static_cast<int>(zoneIds.size())) {
        numThreads = static_cast<int>(zoneIds.size());
    }

    std::vector<pthread_t>        threads(numThreads);
    std::vector<ReportWorkerArgs> args(numThreads);

    const size_t total = zoneIds.size();
    const size_t base  = total / numThreads;
    const size_t extra = total % numThreads;

    size_t cursor = 0;
    for (int t = 0; t < numThreads; ++t) {
        size_t count = base + (static_cast<size_t>(t) < extra ? 1 : 0);
        args[t] = ReportWorkerArgs{
            &connInfo, &zoneIds, cursor, cursor + count,
            &start, &end, &result
        };
        cursor += count;
        pthread_create(&threads[t], nullptr, &reportWorker, &args[t]);
    }

    for (int t = 0; t < numThreads; ++t) {
        pthread_join(threads[t], nullptr);
    }

    return result;
}

}  // namespace parallel
}  // namespace coworkdesk
