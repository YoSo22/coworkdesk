#pragma once

#include <libpq-fe.h>

#include <stdexcept>
#include <string>
#include <vector>

namespace coworkdesk {

// Исключение слоя БД. Несёт код SQLSTATE (если доступен), чтобы вызывающий
// код мог различать, например, нарушение ограничения (двойная бронь).
class DbError : public std::runtime_error {
public:
    explicit DbError(const std::string& msg, std::string sqlstate = {})
        : std::runtime_error(msg), sqlstate_(std::move(sqlstate)) {}

    const std::string& sqlstate() const { return sqlstate_; }

    // 23P01 — exclusion_violation (сработал EXCLUDE no_overlap).
    bool isExclusionViolation() const { return sqlstate_ == "23P01"; }
    // 23505 — unique_violation.
    bool isUniqueViolation() const { return sqlstate_ == "23505"; }

private:
    std::string sqlstate_;
};

// RAII-обёртка над PGresult.
class PgResult {
public:
    explicit PgResult(PGresult* res) : res_(res) {}
    ~PgResult() { if (res_) PQclear(res_); }

    PgResult(const PgResult&) = delete;
    PgResult& operator=(const PgResult&) = delete;
    PgResult(PgResult&& o) noexcept : res_(o.res_) { o.res_ = nullptr; }

    int rows() const { return PQntuples(res_); }
    int cols() const { return PQnfields(res_); }

    bool isNull(int row, int col) const { return PQgetisnull(res_, row, col); }

    std::string get(int row, int col) const {
        if (PQgetisnull(res_, row, col)) return {};
        return std::string(PQgetvalue(res_, row, col));
    }

    PGresult* raw() const { return res_; }

private:
    PGresult* res_;
};

// RAII-обёртка над одним соединением PostgreSQL (libpq).
// ВАЖНО: одно соединение НЕ потокобезопасно. В многопоточном коде каждый
// поток должен работать со своим объектом PgConnection (см. ConnectionPool).
class PgConnection {
public:
    explicit PgConnection(const std::string& connInfo);
    ~PgConnection();

    PgConnection(const PgConnection&) = delete;
    PgConnection& operator=(const PgConnection&) = delete;

    bool isOk() const;
    std::string lastError() const;

    // Выполнить запрос без параметров.
    PgResult exec(const std::string& sql);

    // Выполнить параметризованный запрос ($1, $2, ...).
    PgResult execParams(const std::string& sql,
                        const std::vector<std::string>& params);

    PGconn* raw() const { return conn_; }

private:
    PGconn* conn_;
};

}  // namespace coworkdesk
