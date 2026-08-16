#pragma once

#include "kraken/core/types.hpp"
#include "kraken/core/result.hpp"
#include "kraken/neural_cache/neural_cache.hpp"
#include "kraken/hydration/hydration_engine.hpp"
#include <string>
#include <queue>
#include <unordered_set>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <atomic>

namespace kraken::neural_cache {

struct PrefetchMetrics {
    std::atomic<uint64_t> total_predictions{0};
    std::atomic<uint64_t> prefetch_triggered{0};
    std::atomic<uint64_t> cache_hits{0};
    std::atomic<uint64_t> cache_misses{0};
    std::atomic<uint64_t> bytes_prefetched{0};
    std::atomic<uint64_t> bytes_wasted{0};
    std::atomic<uint64_t> throttled_metered_network{0};

    [[nodiscard]] double GetHitRate() const {
        uint64_t hits = cache_hits.load();
        uint64_t misses = cache_misses.load();
        if (hits + misses == 0) return 0.0;
        return (static_cast<double>(hits) / static_cast<double>(hits + misses)) * 100.0;
    }
};

class PrefetchWorker {
public:
    PrefetchWorker(
        const ClientConfig& config,
        std::shared_ptr<NeuralCache> neural_cache,
        std::shared_ptr<hydration::HydrationEngine> hydration_engine
    );
    ~PrefetchWorker();

    void Start();
    void Stop();

    // Notify worker of user file access
    void OnFileAccess(std::string_view path);

    // Dynamic network throttling state
    void SetMeteredNetwork(bool is_metered);
    [[nodiscard]] bool IsMeteredNetwork() const noexcept;

    [[nodiscard]] const PrefetchMetrics& GetMetrics() const noexcept { return metrics_; }

private:
    void WorkerLoop();
    [[nodiscard]] bool CheckMeteredNetworkStatus();

    ClientConfig config_;
    std::shared_ptr<NeuralCache> neural_cache_;
    std::shared_ptr<hydration::HydrationEngine> hydration_engine_;

    std::atomic<bool> running_{false};
    std::atomic<bool> is_metered_{false};
    std::thread worker_thread_;

    std::mutex queue_mutex_;
    std::condition_variable cv_;
    std::queue<std::string> pending_accesses_;
    std::unordered_set<std::string> prefetched_unopened_;

    PrefetchMetrics metrics_;
};

} // namespace kraken::neural_cache
