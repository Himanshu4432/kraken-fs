#pragma once

#include <string_view>
#include <cstdint>
#include <windows.h>
#include <evntprov.h>

namespace kraken::telemetry {

class EtwProvider {
public:
    static EtwProvider& Instance() {
        static EtwProvider instance;
        return instance;
    }

    void Register();
    void Unregister();

    // Telemetry Events
    void EventHydrationStart(std::string_view path, uint64_t size_bytes);
    void EventHydrationComplete(std::string_view path, double latency_ms, double throughput_mb_s, int32_t status_code);
    void EventTransferRetry(std::string_view path, uint32_t attempt, uint32_t backoff_ms);
    void EventTransferFailed(std::string_view path, int32_t error_code, std::string_view error_message);
    void EventPrefetchPrediction(std::string_view target_path, float confidence, std::string_view model_type);
    void EventCacheHit(std::string_view path, std::string_view cache_layer);
    void EventCacheMiss(std::string_view path);
    void EventQueueDepth(uint32_t active_hydrations, uint32_t queued_prefetches);

    [[nodiscard]] bool IsEnabled() const noexcept { return is_registered_ && reg_handle_ != 0; }

private:
    EtwProvider();
    ~EtwProvider();

    REGHANDLE reg_handle_{0};
    bool is_registered_{false};
};

#define KRAKEN_ETW_HYDRATION_START(path, sz)       ::kraken::telemetry::EtwProvider::Instance().EventHydrationStart(path, sz)
#define KRAKEN_ETW_HYDRATION_COMPLETE(p, lat, tp, st) ::kraken::telemetry::EtwProvider::Instance().EventHydrationComplete(p, lat, tp, st)
#define KRAKEN_ETW_TRANSFER_RETRY(p, att, bo)     ::kraken::telemetry::EtwProvider::Instance().EventTransferRetry(p, att, bo)
#define KRAKEN_ETW_TRANSFER_FAILED(p, code, msg)   ::kraken::telemetry::EtwProvider::Instance().EventTransferFailed(p, code, msg)
#define KRAKEN_ETW_PREFETCH(p, conf, model)       ::kraken::telemetry::EtwProvider::Instance().EventPrefetchPrediction(p, conf, model)
#define KRAKEN_ETW_CACHE_HIT(p, layer)            ::kraken::telemetry::EtwProvider::Instance().EventCacheHit(p, layer)
#define KRAKEN_ETW_CACHE_MISS(p)                  ::kraken::telemetry::EtwProvider::Instance().EventCacheMiss(p)
#define KRAKEN_ETW_QUEUE_DEPTH(act, q)            ::kraken::telemetry::EtwProvider::Instance().EventQueueDepth(act, q)

} // namespace kraken::telemetry
