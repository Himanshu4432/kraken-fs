#include "kraken/neural_cache/prefetch_worker.hpp"
#include "kraken/core/logger.hpp"
#include "kraken/core/path_utils.hpp"
#include "kraken/telemetry/etw_provider.hpp"
#include <windows.h>

namespace kraken::neural_cache {

PrefetchWorker::PrefetchWorker(
    const ClientConfig& config,
    std::shared_ptr<NeuralCache> neural_cache,
    std::shared_ptr<hydration::HydrationEngine> hydration_engine
) : config_(config),
    neural_cache_(std::move(neural_cache)),
    hydration_engine_(std::move(hydration_engine)) {}

PrefetchWorker::~PrefetchWorker() {
    Stop();
}

void PrefetchWorker::Start() {
    if (running_.load()) return;
    running_.store(true);
    worker_thread_ = std::thread(&PrefetchWorker::WorkerLoop, this);
    KRAKEN_LOG_INFO("PrefetchWorker", "NeuralCache background prefetch worker started");
}

void PrefetchWorker::Stop() {
    if (!running_.load()) return;
    running_.store(false);
    cv_.notify_all();
    if (worker_thread_.joinable()) {
        worker_thread_.join();
    }
    KRAKEN_LOG_INFO("PrefetchWorker", "NeuralCache background prefetch worker stopped");
}

void PrefetchWorker::SetMeteredNetwork(bool is_metered) {
    is_metered_.store(is_metered);
}

bool PrefetchWorker::IsMeteredNetwork() const noexcept {
    return is_metered_.load();
}

bool PrefetchWorker::CheckMeteredNetworkStatus() {
    // Check if network is cost-constrained / metered
    return is_metered_.load();
}

void PrefetchWorker::OnFileAccess(std::string_view path) {
    std::string norm = path_utils::NormalizeVirtualPath(path);

    {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        
        // Check if this file was previously prefetched
        if (prefetched_unopened_.find(norm) != prefetched_unopened_.end()) {
            metrics_.cache_hits++;
            prefetched_unopened_.erase(norm);
            KRAKEN_ETW_CACHE_HIT(norm, "NeuralCache");
            KRAKEN_LOG_INFO("PrefetchWorker", "PREFETCH CACHE HIT on file: {}", norm);
        } else {
            metrics_.cache_misses++;
            KRAKEN_ETW_CACHE_MISS(norm);
        }

        if (pending_accesses_.size() < config_.max_prefetch_queue_depth) {
            pending_accesses_.push(norm);
            cv_.notify_one();
        }
    }
}

void PrefetchWorker::WorkerLoop() {
    // Set thread priority to background / low priority
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);

    while (running_.load()) {
        std::string current_path;
        {
            std::unique_lock<std::mutex> lock(queue_mutex_);
            cv_.wait(lock, [this]() {
                return !running_.load() || !pending_accesses_.empty();
            });

            if (!running_.load()) break;

            current_path = std::move(pending_accesses_.front());
            pending_accesses_.pop();
        }

        if (config_.pause_on_metered_network && CheckMeteredNetworkStatus()) {
            metrics_.throttled_metered_network++;
            KRAKEN_LOG_WARN("PrefetchWorker", "Prefetching throttled due to metered network connection");
            continue;
        }

        // Run next-file prediction
        metrics_.total_predictions++;
        auto candidates = neural_cache_->GetPrefetchCandidates(
            current_path,
            config_.prefetch_confidence_threshold,
            2 // Prefetch top 2 files
        );

        for (const auto& candidate : candidates) {
            if (!running_.load()) break;

            KRAKEN_ETW_PREFETCH(candidate.target_path, candidate.confidence, candidate.model_name);
            KRAKEN_LOG_INFO("PrefetchWorker", "Predicted next file: {} (Confidence: {:.2f}%, Model: {})",
                candidate.target_path, candidate.confidence * 100.0f, candidate.model_name);

            // Execute background prefetch via HydrationEngine
            Status hydrate_res = hydration_engine_->HydrateFile(candidate.target_path);
            if (hydrate_res.ok()) {
                metrics_.prefetch_triggered++;
                {
                    std::lock_guard<std::mutex> lock(queue_mutex_);
                    prefetched_unopened_.insert(candidate.target_path);
                }
            }
        }
    }
}

} // namespace kraken::neural_cache
