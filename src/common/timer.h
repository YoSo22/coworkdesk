#pragma once

#include <chrono>

namespace coworkdesk {

// Простой таймер на основе монотонных часов для замеров производительности.
class Timer {
public:
    Timer() { reset(); }

    void reset() { start_ = Clock::now(); }

    // Прошедшее время в миллисекундах (с дробной частью).
    double elapsedMs() const {
        auto end = Clock::now();
        std::chrono::duration<double, std::milli> d = end - start_;
        return d.count();
    }

    double elapsedSec() const { return elapsedMs() / 1000.0; }

private:
    using Clock = std::chrono::steady_clock;
    Clock::time_point start_;
};

}  // namespace coworkdesk
