cmake_minimum_required(VERSION 3.16)
project(coworkdesk LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall -Wextra")

# --- Dependencies -----------------------------------------------------------
# POSIX threads (pthread) — обязательны для проекта.
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)

# libpq — клиентская библиотека PostgreSQL.
find_package(PostgreSQL REQUIRED)
find_package(OpenSSL REQUIRED)

# --- Common library ---------------------------------------------------------
add_library(coworkdesk_core STATIC
    src/common/protocol.cpp
    src/auth/password.cpp
    src/auth/session_manager.cpp
    src/db/connection.cpp
    src/db/connection_pool.cpp
    src/db/repository.cpp
    src/parallel/thread_pool.cpp
    src/parallel/parallel_search.cpp
    src/parallel/parallel_report.cpp
    src/server/http_util.cpp
    src/server/web_api.cpp
)
target_include_directories(coworkdesk_core PUBLIC src)
target_link_libraries(coworkdesk_core
    PUBLIC PostgreSQL::PostgreSQL Threads::Threads OpenSSL::Crypto)

# --- Server -----------------------------------------------------------------
add_executable(coworkdesk_server
    src/server/tcp_server.cpp
    src/server/http_server.cpp
    src/server/request_handler.cpp
    src/server/main_server.cpp
)
target_link_libraries(coworkdesk_server PRIVATE coworkdesk_core)

# --- Client -----------------------------------------------------------------
add_executable(coworkdesk_client
    src/client/main_client.cpp
)
target_link_libraries(coworkdesk_client PRIVATE coworkdesk_core)

# --- Benchmark / load simulator ---------------------------------------------
add_executable(coworkdesk_bench
    src/benchmark/main_benchmark.cpp
)
target_link_libraries(coworkdesk_bench PRIVATE coworkdesk_core)
