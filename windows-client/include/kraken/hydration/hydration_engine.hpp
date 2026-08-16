#pragma once

#include "kraken/core/types.hpp"
#include "kraken/core/result.hpp"
#include "kraken/cfapi/cf_types.hpp"
#include "kraken/cfapi/cf_sync_root.hpp"
#include "kraken/cfapi/placeholder_manager.hpp"
#include "kraken/storage/metadata_store.hpp"
#include "kraken/transfer/transfer_engine.hpp"
#include <string>
#include <memory>
#include <unordered_map>
#include <mutex>
#include <atomic>

namespace kraken::hydration {

class HydrationEngine {
public:
    HydrationEngine(
        const ClientConfig& config,
        std::shared_ptr<storage::MetadataStore> metadata_store,
        std::shared_ptr<transfer::TransferEngine> transfer_engine,
        std::shared_ptr<cfapi::CfSyncRoot> sync_root,
        std::shared_ptr<cfapi::PlaceholderManager> placeholder_manager
    );
    ~HydrationEngine();

    // Starts the hydration callback listener on the sync root
    [[nodiscard]] Status Start();
    void Stop();

    // Direct manual hydration of a virtual path (e.g. for prefetching)
    [[nodiscard]] Status HydrateFile(
        std::string_view virtual_path,
        const std::atomic<bool>* cancel_token = nullptr
    );

    // Cancel ongoing hydration
    void CancelHydration(std::string_view virtual_path);

    // Callback handlers invoked by Windows Cloud Filter driver
    void OnFetchData(const CF_CALLBACK_INFO* callback_info, const CF_CALLBACK_PARAMETERS* callback_params);
    void OnCancelFetchData(const CF_CALLBACK_INFO* callback_info, const CF_CALLBACK_PARAMETERS* callback_params);
    void OnFetchPlaceholders(const CF_CALLBACK_INFO* callback_info, const CF_CALLBACK_PARAMETERS* callback_params);
    void OnDehydrate(const CF_CALLBACK_INFO* callback_info, const CF_CALLBACK_PARAMETERS* callback_params);

    [[nodiscard]] size_t GetActiveHydrationCount() const noexcept;

private:
    ClientConfig config_;
    std::shared_ptr<storage::MetadataStore> metadata_store_;
    std::shared_ptr<transfer::TransferEngine> transfer_engine_;
    std::shared_ptr<cfapi::CfSyncRoot> sync_root_;
    std::shared_ptr<cfapi::PlaceholderManager> placeholder_manager_;

    struct ActiveTransfer {
        std::atomic<bool> cancel_flag{false};
        int64_t start_time_ns{0};
    };

    std::mutex transfers_mutex_;
    std::unordered_map<std::string, std::shared_ptr<ActiveTransfer>> active_transfers_;
    std::atomic<bool> running_{false};
};

} // namespace kraken::hydration
