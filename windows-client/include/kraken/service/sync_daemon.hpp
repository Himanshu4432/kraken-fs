#pragma once

#include "kraken/core/types.hpp"
#include "kraken/core/result.hpp"
#include "kraken/storage/metadata_store.hpp"
#include "kraken/transfer/transfer_engine.hpp"
#include "kraken/cfapi/cf_sync_root.hpp"
#include "kraken/cfapi/placeholder_manager.hpp"
#include "kraken/hydration/hydration_engine.hpp"
#include "kraken/neural_cache/neural_cache.hpp"
#include "kraken/neural_cache/prefetch_worker.hpp"
#include "kraken/telemetry/etw_provider.hpp"
#include <memory>
#include <thread>
#include <atomic>

namespace kraken::service {

class SyncDaemon {
public:
    explicit SyncDaemon(ClientConfig config);
    ~SyncDaemon();

    // Start all sync subsystems (metadata, CfAPI, hydration, NeuralCache prefetcher, ETW)
    [[nodiscard]] Status Start();
    void Stop();

    // Periodic remote directory pull from KrakenFS Filer
    [[nodiscard]] Status SynchronizeRemoteMetadata();

    [[nodiscard]] bool IsRunning() const noexcept { return running_.load(); }
    [[nodiscard]] const ClientConfig& GetConfig() const noexcept { return config_; }

    [[nodiscard]] std::shared_ptr<storage::MetadataStore> GetMetadataStore() const { return metadata_store_; }
    [[nodiscard]] std::shared_ptr<transfer::TransferEngine> GetTransferEngine() const { return transfer_engine_; }
    [[nodiscard]] std::shared_ptr<neural_cache::NeuralCache> GetNeuralCache() const { return neural_cache_; }

private:
    void BackgroundSyncLoop();

    ClientConfig config_;
    std::shared_ptr<storage::MetadataStore> metadata_store_;
    std::shared_ptr<transfer::TransferEngine> transfer_engine_;
    std::shared_ptr<cfapi::CfSyncRoot> sync_root_;
    std::shared_ptr<cfapi::PlaceholderManager> placeholder_manager_;
    std::shared_ptr<hydration::HydrationEngine> hydration_engine_;
    std::shared_ptr<neural_cache::NeuralCache> neural_cache_;
    std::shared_ptr<neural_cache::PrefetchWorker> prefetch_worker_;

    std::atomic<bool> running_{false};
    std::thread sync_thread_;
};

} // namespace kraken::service
