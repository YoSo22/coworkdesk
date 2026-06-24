#pragma once

#include <pthread.h>

#include <functional>
#include <queue>
#include <vector>

namespace coworkdesk {

// Пул потоков на чистом POSIX threads (pthread).
//
// Реализует классическую схему «производитель — потребитель»:
//   * главный поток кладёт задачи в очередь (submit);
//   * рабочие потоки забирают и выполняют их.
// Синхронизация — pthread_mutex_t (защита очереди) + pthread_cond_t
// (ожидание появления задач / сигнала остановки).
class ThreadPool {
public:
    using Task = std::function<void()>;

    explicit ThreadPool(int numThreads);
    ~ThreadPool();

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    // Поставить задачу в очередь на выполнение.
    void submit(Task task);

    // Дождаться завершения текущих задач и остановить все потоки.
    void shutdown();

    int size() const { return static_cast<int>(threads_.size()); }

private:
    static void* trampoline(void* self);  // C-совместимая точка входа pthread
    void workerLoop();

    std::vector<pthread_t> threads_;
    std::queue<Task>       tasks_;

    pthread_mutex_t mutex_;
    pthread_cond_t  cond_;
    bool            stop_;
};

}  // namespace coworkdesk
