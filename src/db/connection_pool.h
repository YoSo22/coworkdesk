#pragma once

#include <pthread.h>

#include <memory>
#include <string>
#include <vector>

#include "db/connection.h"

namespace coworkdesk {

// Потокобезопасный пул соединений с PostgreSQL.
//
// Соединения libpq не потокобезопасны, поэтому каждый поток должен
// эксклюзивно владеть соединением на время запроса. Пул выдаёт свободное
// соединение (acquire) и принимает его обратно (release). Синхронизация
// построена на POSIX-примитивах: pthread_mutex_t + pthread_cond_t.
class ConnectionPool {
public:
    ConnectionPool(const std::string& connInfo, int size);
    ~ConnectionPool();

    ConnectionPool(const ConnectionPool&) = delete;
    ConnectionPool& operator=(const ConnectionPool&) = delete;

    // Взять свободное соединение. Блокирует поток, пока пул пуст.
    PgConnection* acquire();

    // Вернуть соединение в пул и разбудить ожидающий поток.
    void release(PgConnection* conn);

    int size() const { return static_cast<int>(all_.size()); }

    // RAII-захват соединения: автоматически возвращает его в пул.
    class Lease {
    public:
        Lease(ConnectionPool& pool, PgConnection* conn)
            : pool_(pool), conn_(conn) {}
        ~Lease() { if (conn_) pool_.release(conn_); }

        Lease(const Lease&) = delete;
        Lease& operator=(const Lease&) = delete;
        Lease(Lease&& o) noexcept : pool_(o.pool_), conn_(o.conn_) {
            o.conn_ = nullptr;
        }

        PgConnection* operator->() const { return conn_; }
        PgConnection& operator*() const { return *conn_; }
        PgConnection* get() const { return conn_; }

    private:
        ConnectionPool& pool_;
        PgConnection*   conn_;
    };

    Lease lease() { return Lease(*this, acquire()); }

private:
    std::vector<std::unique_ptr<PgConnection>> all_;   // владение соединениями
    std::vector<PgConnection*>                 free_;  // свободные соединения

    pthread_mutex_t mutex_;
    pthread_cond_t  cond_;
};

}  // namespace coworkdesk
