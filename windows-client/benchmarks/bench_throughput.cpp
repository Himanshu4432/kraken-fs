#include "benchmark_framework.hpp"
#include "kraken/core/buffer.hpp"
#include "kraken/core/crypto_utils.hpp"
#include <vector>

namespace kraken::bench {

void RunThroughputBenchmarks() {
    std::cout << "\n>>> [2/3] Benchmarking Streaming Hydration & Chunk Hash Throughput <<<\n\n";

    const size_t chunk_size = 4 * 1024 * 1024; // 4 MB chunk
    const size_t iterations = 50;
    std::vector<uint8_t> raw_chunk(chunk_size, 0xAB);

    std::vector<double> hash_latencies;
    auto total_start = std::chrono::high_resolution_clock::now();

    for (size_t i = 0; i < iterations; ++i) {
        auto iter_start = std::chrono::high_resolution_clock::now();
        std::string hash = crypto::Sha256Hex(std::span<const uint8_t>(raw_chunk.data(), raw_chunk.size()));
        auto iter_end = std::chrono::high_resolution_clock::now();
        double ms = std::chrono::duration<double, std::milli>(iter_end - iter_start).count();
        hash_latencies.push_back(ms);
    }

    auto total_end = std::chrono::high_resolution_clock::now();
    double total_sec = std::chrono::duration<double>(total_end - total_start).count();
    double total_mb = (chunk_size * iterations) / (1024.0 * 1024.0);

    auto stats = CalculateStats("Streaming SHA-256 Chunk Hash & Verification (4MB chunks)", hash_latencies, total_mb, total_sec);
    PrintBenchmarkStats(stats);
}

} // namespace kraken::bench
