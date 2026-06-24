#pragma once

#include <string>
#include <vector>

#include "db/connection.h"
#include "db/repository.h"

namespace coworkdesk {
namespace parallel {

// Последовательный поиск свободных мест по списку зон (одно соединение).
std::vector<Desk> searchSequential(PgConnection& c,
                                   const std::vector<int>& zoneIds,
                                   const std::string& start,
                                   const std::string& end);

// Параллельный поиск: зоны распределяются между numThreads потоками,
// каждый поток открывает СВОЁ соединение с PostgreSQL (libpq не
// потокобезопасен), результаты сливаются под общим мьютексом.
std::vector<Desk> searchParallel(const std::string& connInfo,
                                 const std::vector<int>& zoneIds,
                                 const std::string& start,
                                 const std::string& end,
                                 int numThreads);

}  // namespace parallel
}  // namespace coworkdesk
