#pragma once

#include <iostream>
#include <vector>
#include <string>
#include <chrono>
#include <algorithm>
#include <iomanip>
#include <windows.h>
#include <psapi.h>

namespace kraken::bench {

struct BenchmarkStats {
    std::string name;
    size_t iterations{0};
    double p50_ms{0.0};
    double p90_ms{0.0};
    double p95_ms{0.0};
    double p99_ms{0.0};
    double mean_ms{0.0};
    double min_ms{0.0};
    double max_ms{0.0};
    double throughput_mb_s{0.0};
    size_t peak_working_set_kb{0};
};

inline size_t GetProcessMemoryWorkingSetKb() {
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return pmc.WorkingSetSize / 1024;
    }
    return 0;
}

inline BenchmarkStats CalculateStats(std::string name, std::vector<double>& latencies_ms, double total_mb = 0.0, double total_time_sec = 0.0) {
    BenchmarkStats stats;
    stats.name = std::move(name);
    stats.iterations = latencies_ms.size();

    if (latencies_ms.empty()) return stats;

    std::sort(latencies_ms.begin(), latencies_ms.end());

    double sum = 0.0;
    for (double d : latencies_ms) sum += d;

    stats.mean_ms = sum / static_cast<double>(latencies_ms.size());
    stats.min_ms = latencies_ms.front();
    stats.max_ms = latencies_ms.back();
    stats.p50_ms = latencies_ms[static_cast<size_t>(latencies_ms.size() * 0.50)];
    stats.p90_ms = latencies_ms[static_cast<size_t>(latencies_ms.size() * 0.90)];
    stats.p95_ms = latencies_ms[static_cast<size_t>(latencies_ms.size() * 0.95)];
    stats.p99_ms = latencies_ms[static_cast<size_t>(latencies_ms.size() * 0.99)];
    stats.peak_working_set_kb = GetProcessMemoryWorkingSetKb();

    if (total_time_sec > 0.0 && total_mb > 0.0) {
        stats.throughput_mb_s = total_mb / total_time_sec;
    }

    return stats;
}

inline void PrintBenchmarkStats(const BenchmarkStats& s) {
    std::cout << "--------------------------------------------------------\n"
              << " Benchmark: " << s.name << " (" << s.iterations << " iterations)\n"
              << "--------------------------------------------------------\n"
              << "  p50 Latency:  " << std::fixed << std::setprecision(3) << s.p50_ms << " ms\n"
              << "  p90 Latency:  " << s.p90_ms << " ms\n"
              << "  p95 Latency:  " << s.p95_ms << " ms\n"
              << "  p99 Latency:  " << s.p99_ms << " ms\n"
              << "  Mean Latency: " << s.mean_ms << " ms (Min: " << s.min_ms << " ms, Max: " << s.max_ms << " ms)\n";
    if (s.throughput_mb_s > 0.0) {
        std::cout << "  Throughput:   " << std::fixed << std::setprecision(2) << s.throughput_mb_s << " MB/s\n";
    }
    std::cout << "  Peak Memory:  " << s.peak_working_set_kb << " KB\n"
              << "--------------------------------------------------------\n\n";
}

} // namespace kraken::bench
