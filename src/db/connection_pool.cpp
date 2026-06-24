#include "db/connection_pool.h"

namespace coworkdesk {

ConnectionPool::ConnectionPool(const std::string& connInfo, int size) {
    pthread_mutex_init(&mutex_, nullptr);
    pthread_cond_init(&cond_, nullptr);

    if (size < 1) size = 1;
    all_.reserve(size);
    free_.reserve(size);

    for (int i = 0; i < size; ++i) {
        auto conn = std::make_unique<PgConnection>(connInfo);
        free_.push_back(conn.get());
        all_.push_back(std::move(conn));
    }
}

ConnectionPool::~ConnectionPool() {
    pthread_mutex_destroy(&mutex_);
    pthread_cond_destroy(&cond_);
    // unique_ptr сам закроет соединения (PQfinish).
}

PgConnection* ConnectionPool::acquire() {
    pthread_mutex_lock(&mutex_);
    while (free_.empty()) {
        // Пул исчерпан — ждём, пока кто-нибудь вернёт соединение.
        pthread_cond_wait(&cond_, &mutex_);
    }
    PgConnection* conn = free_.back();
    free_.pop_back();
    pthread_mutex_unlock(&mutex_);
    return conn;
}

void ConnectionPool::release(PgConnection* conn) {
    pthread_mutex_lock(&mutex_);
    free_.push_back(conn);
    // Будим один ожидающий поток.
    pthread_cond_signal(&cond_);
    pthread_mutex_unlock(&mutex_);
}

}  // namespace coworkdesk
