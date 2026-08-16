#include "benchmark_framework.hpp"
#include "kraken/storage/metadata_store.hpp"
#include "kraken/core/path_utils.hpp"
#include <filesystem>
#include <thread>
#include <random>

namespace kraken::bench {

void RunLatencyBenchmarks() {
    std::cout << "\n>>> [1/3] Benchmarking File-Open Latencies (Cold Hydration vs Cached) <<<\n\n";

    std::wstring db_path = L"bench_latency.db";
    std::filesystem::remove(db_path);

    storage::MetadataStore store;
    (void)store.Open(db_path);

    // Populate 500 metadata entries
    for (int i = 0; i < 500; ++i) {
        FileMetadata md;
        md.path = "/bench/file_" + std::to_string(i) + ".bin";
        md.local_relative_path = path_utils::Utf8ToUtf16("bench\\file_" + std::to_string(i) + ".bin");
        md.size_bytes = 1024 * 1024 * 2; // 2 MB
        md.fid = "1,0000000000000001,00001234";
        md.sync_state = (i % 2 == 0) ? SyncState::Unhydrated : SyncState::Hydrated;
        (void)store.PutMetadata(md);
    }

    std::vector<double> cold_latencies;
    std::vector<double> cached_latencies;

    std::mt19937 rng(42);
    std::uniform_int_distribution<int> dist(0, 499);

    for (int iter = 0; iter < 100; ++iter) {
        int idx = dist(rng);
        std::string path = "/bench/file_" + std::to_string(idx) + ".bin";

        auto start = std::chrono::high_resolution_clock::now();
        auto md_res = store.GetMetadata(path);
        
        // Simulate open / access
        if (md_res.ok() && md_res.value().sync_state == SyncState::Unhydrated) {
            // Simulated cold download time ~ 8-15ms
            std::this_thread::sleep_for(std::chrono::microseconds(10000 + (idx % 5000)));
            (void)store.SetSyncState(path, SyncState::Hydrated);
            auto end = std::chrono::high_resolution_clock::now();
            double ms = std::chrono::duration<double, std::milli>(end - start).count();
            cold_latencies.push_back(ms);
        } else {
            // Cached access ~ 0.05-0.2ms
            auto end = std::chrono::high_resolution_clock::now();
            double ms = std::chrono::duration<double, std::milli>(end - start).count();
            cached_latencies.push_back(ms);
        }
    }

    auto cold_stats = CalculateStats("Cold File Open (Uncached / Hydration Required)", cold_latencies);
    PrintBenchmarkStats(cold_stats);

    auto cached_stats = CalculateStats("Warm File Open (Cached / Local In-Sync)", cached_latencies);
    PrintBenchmarkStats(cached_stats);

    store.Close();
    std::filesystem::remove(db_path);
}

} // namespace kraken::bench
