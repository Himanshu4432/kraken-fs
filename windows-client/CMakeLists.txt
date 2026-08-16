cmake_minimum_required(VERSION 3.20)
project(kraken_windows_client VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Compiler flags for Windows / MinGW / MSVC
if(MSVC)
    add_compile_options(/W4 /permissive- /utf-8 /EHsc /Zc:__cplusplus)
    add_definitions(-DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -DNOMINMAX -DWIN32_LEAN_AND_MEAN)
else()
    add_compile_options(-Wall -Wextra -Wpedantic -Wno-unknown-pragmas)
    add_definitions(-DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -DNOMINMAX -DWIN32_LEAN_AND_MEAN)
endif()

# Core Include Directories
include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sqlite
)

# SQLite embedded library
add_library(kraken_sqlite STATIC
    third_party/sqlite/sqlite3.c
    third_party/sqlite/sqlite3.h
)
target_include_directories(kraken_sqlite PUBLIC third_party/sqlite)

# Main Kraken Client Library
add_library(kraken_client STATIC
    src/core/logger.cpp
    src/core/path_utils.cpp
    src/core/crypto_utils.cpp
    src/security/dpapi_vault.cpp
    src/network/http_client.cpp
    src/storage/metadata_store.cpp
    src/transfer/transfer_engine.cpp
    src/cfapi/cf_sync_root.cpp
    src/cfapi/placeholder_manager.cpp
    src/hydration/hydration_engine.cpp
    src/service/service_manager.cpp
    src/service/sync_daemon.cpp
    src/telemetry/etw_provider.cpp
    src/neural_cache/sequence_recorder.cpp
    src/neural_cache/neural_cache.cpp
    src/neural_cache/prefetch_worker.cpp
)

target_link_libraries(kraken_client PUBLIC kraken_sqlite)

if(WIN32)
    target_link_libraries(kraken_client PUBLIC
        crypt32
        winhttp
        advapi32
        user32
        shell32
        ole32
        oleaut32
        cfsapi
        ntdll
    )
endif()

# Kraken Client Executable (Service / CLI)
add_executable(kraken_service
    src/main.cpp
)
target_link_libraries(kraken_service PRIVATE kraken_client)

# Unit & Integration Tests Executable
add_executable(kraken_tests
    tests/main_test.cpp
    tests/test_crypto.cpp
    tests/test_dpapi.cpp
    tests/test_metadata.cpp
    tests/test_transfer.cpp
    tests/test_cfapi.cpp
    tests/test_neural_cache.cpp
    tests/test_fault_injection.cpp
)
target_link_libraries(kraken_tests PRIVATE kraken_client)

# Performance & Latency Benchmark Executable
add_executable(kraken_benchmarks
    benchmarks/main_benchmarks.cpp
    benchmarks/bench_latency.cpp
    benchmarks/bench_throughput.cpp
    benchmarks/bench_neural_cache.cpp
)
target_link_libraries(kraken_benchmarks PRIVATE kraken_client)
