#include "parallel/thread_pool.h"

namespace coworkdesk {

ThreadPool::ThreadPool(int numThreads) : stop_(false) {
    pthread_mutex_init(&mutex_, nullptr);
    pthread_cond_init(&cond_, nullptr);

    if (numThreads < 1) numThreads = 1;
    threads_.resize(numThreads);
    for (int i = 0; i < numThreads; ++i) {
        pthread_create(&threads_[i], nullptr, &ThreadPool::trampoline, this);
    }
}

ThreadPool::~ThreadPool() {
    shutdown();
    pthread_mutex_destroy(&mutex_);
    pthread_cond_destroy(&cond_);
}

void ThreadPool::submit(Task task) {
    pthread_mutex_lock(&mutex_);
    tasks_.push(std::move(task));
    pthread_cond_signal(&cond_);  // будим одного рабочего
    pthread_mutex_unlock(&mutex_);
}

void ThreadPool::shutdown() {
    pthread_mutex_lock(&mutex_);
    if (stop_) {
        pthread_mutex_unlock(&mutex_);
        return;
    }
    stop_ = true;
    pthread_cond_broadcast(&cond_);  // будим всех
    pthread_mutex_unlock(&mutex_);

    for (pthread_t& t : threads_) {
        pthread_join(t, nullptr);
    }
    threads_.clear();
}

void* ThreadPool::trampoline(void* self) {
    static_cast<ThreadPool*>(self)->workerLoop();
    return nullptr;
}

void ThreadPool::workerLoop() {
    for (;;) {
        Task task;
        pthread_mutex_lock(&mutex_);
        // Ждём, пока есть задачи или поступила команда остановки.
        while (tasks_.empty() && !stop_) {
            pthread_cond_wait(&cond_, &mutex_);
        }
        if (stop_ && tasks_.empty()) {
            pthread_mutex_unlock(&mutex_);
            return;
        }
        task = std::move(tasks_.front());
        tasks_.pop();
        pthread_mutex_unlock(&mutex_);

        // Выполняем задачу вне блокировки, чтобы не держать мьютекс.
        task();
    }
}

}  // namespace coworkdesk
