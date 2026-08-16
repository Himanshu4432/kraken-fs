#include <iostream>
#include "kraken/core/logger.hpp"

namespace kraken::bench {
    void RunLatencyBenchmarks();
    void RunThroughputBenchmarks();
    void RunNeuralCacheBenchmarks();
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    kraken::Logger::Instance().SetLevel(kraken::LogLevel::Warn);

    std::cout << "========================================================\n"
              << " KrakenFS Windows Client - Performance Benchmark Suite\n"
              << "========================================================\n";

    kraken::bench::RunLatencyBenchmarks();
    kraken::bench::RunThroughputBenchmarks();
    kraken::bench::RunNeuralCacheBenchmarks();

    return 0;
}
