#pragma once

#include <string>
#include <vector>

#include "db/connection.h"
#include "db/repository.h"

namespace coworkdesk {
namespace parallel {

// Последовательный отчёт о загрузке по списку зон (одно соединение).
std::vector<ZoneOccupancy> reportSequential(PgConnection& c,
                                            const std::vector<int>& zoneIds,
                                            const std::string& start,
                                            const std::string& end);

// Параллельный отчёт: зоны распределяются между потоками, каждый поток
// считает статистику по своим зонам через собственное соединение.
std::vector<ZoneOccupancy> reportParallel(const std::string& connInfo,
                                          const std::vector<int>& zoneIds,
                                          const std::string& start,
                                          const std::string& end,
                                          int numThreads);

}  // namespace parallel
}  // namespace coworkdesk
