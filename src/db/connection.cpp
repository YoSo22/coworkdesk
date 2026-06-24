#include "db/connection.h"

#include <vector>

namespace coworkdesk {

PgConnection::PgConnection(const std::string& connInfo) {
    conn_ = PQconnectdb(connInfo.c_str());
    if (PQstatus(conn_) != CONNECTION_OK) {
        std::string msg = PQerrorMessage(conn_);
        PQfinish(conn_);
        conn_ = nullptr;
        throw DbError("Не удалось подключиться к PostgreSQL: " + msg);
    }
}

PgConnection::~PgConnection() {
    if (conn_) PQfinish(conn_);
}

bool PgConnection::isOk() const {
    return conn_ && PQstatus(conn_) == CONNECTION_OK;
}

std::string PgConnection::lastError() const {
    return conn_ ? std::string(PQerrorMessage(conn_)) : "no connection";
}

PgResult PgConnection::exec(const std::string& sql) {
    PGresult* res = PQexec(conn_, sql.c_str());
    ExecStatusType st = PQresultStatus(res);
    if (st != PGRES_TUPLES_OK && st != PGRES_COMMAND_OK) {
        std::string msg = PQresultErrorMessage(res);
        const char* ss = PQresultErrorField(res, PG_DIAG_SQLSTATE);
        std::string sqlstate = ss ? ss : "";
        PQclear(res);
        throw DbError(msg, sqlstate);
    }
    return PgResult(res);
}

PgResult PgConnection::execParams(const std::string& sql,
                                 const std::vector<std::string>& params) {
    std::vector<const char*> values;
    values.reserve(params.size());
    for (const auto& p : params) values.push_back(p.c_str());

    PGresult* res = PQexecParams(
        conn_, sql.c_str(),
        static_cast<int>(params.size()),
        nullptr,                 // типы выводятся сервером
        values.data(),
        nullptr,                 // длины (для текстовых не нужны)
        nullptr,                 // форматы (0 = текст)
        0);                      // текстовый результат

    ExecStatusType st = PQresultStatus(res);
    if (st != PGRES_TUPLES_OK && st != PGRES_COMMAND_OK) {
        std::string msg = PQresultErrorMessage(res);
        const char* ss = PQresultErrorField(res, PG_DIAG_SQLSTATE);
        std::string sqlstate = ss ? ss : "";
        PQclear(res);
        throw DbError(msg, sqlstate);
    }
    return PgResult(res);
}

}  // namespace coworkdesk
