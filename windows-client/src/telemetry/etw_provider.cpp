#include "kraken/telemetry/etw_provider.hpp"
#include "kraken/core/logger.hpp"

namespace kraken::telemetry {

// Provider GUID: {5B8A8D56-1F2A-4D78-9B2E-31B73AC875F2}
static const GUID KRAKEN_ETW_GUID = 
{ 0x5b8a8d56, 0x1f2a, 0x4d78, { 0x9b, 0x2e, 0x31, 0xb7, 0x3a, 0xc8, 0x75, 0xf2 } };

EtwProvider::EtwProvider() {
    Register();
}

EtwProvider::~EtwProvider() {
    Unregister();
}

void EtwProvider::Register() {
    if (is_registered_) return;
    ULONG status = EventRegister(&KRAKEN_ETW_GUID, nullptr, nullptr, &reg_handle_);
    if (status == ERROR_SUCCESS) {
        is_registered_ = true;
        KRAKEN_LOG_INFO("ETW", "KrakenFS ETW Provider registered successfully");
    }
}

void EtwProvider::Unregister() {
    if (is_registered_ && reg_handle_ != 0) {
        EventUnregister(reg_handle_);
        reg_handle_ = 0;
        is_registered_ = false;
    }
}

void EtwProvider::EventHydrationStart(std::string_view path, uint64_t size_bytes) {
    if (!IsEnabled()) return;
    EVENT_DATA_DESCRIPTOR desc[2];
    EventDataDescCreate(&desc[0], path.data(), static_cast<ULONG>(path.size()));
    EventDataDescCreate(&desc[1], &size_bytes, sizeof(size_bytes));
    EventWrite(reg_handle_, nullptr, 2, desc);
}

void EtwProvider::EventHydrationComplete(std::string_view path, double latency_ms, double throughput_mb_s, int32_t status_code) {
    if (!IsEnabled()) return;
    EVENT_DATA_DESCRIPTOR desc[4];
    EventDataDescCreate(&desc[0], path.data(), static_cast<ULONG>(path.size()));
    EventDataDescCreate(&desc[1], &latency_ms, sizeof(latency_ms));
    EventDataDescCreate(&desc[2], &throughput_mb_s, sizeof(throughput_mb_s));
    EventDataDescCreate(&desc[3], &status_code, sizeof(status_code));
    EventWrite(reg_handle_, nullptr, 4, desc);
}

void EtwProvider::EventTransferRetry(std::string_view path, uint32_t attempt, uint32_t backoff_ms) {
    if (!IsEnabled()) return;
    EVENT_DATA_DESCRIPTOR desc[3];
    EventDataDescCreate(&desc[0], path.data(), static_cast<ULONG>(path.size()));
    EventDataDescCreate(&desc[1], &attempt, sizeof(attempt));
    EventDataDescCreate(&desc[2], &backoff_ms, sizeof(backoff_ms));
    EventWrite(reg_handle_, nullptr, 3, desc);
}

void EtwProvider::EventTransferFailed(std::string_view path, int32_t error_code, std::string_view error_message) {
    if (!IsEnabled()) return;
    EVENT_DATA_DESCRIPTOR desc[3];
    EventDataDescCreate(&desc[0], path.data(), static_cast<ULONG>(path.size()));
    EventDataDescCreate(&desc[1], &error_code, sizeof(error_code));
    EventDataDescCreate(&desc[2], error_message.data(), static_cast<ULONG>(error_message.size()));
    EventWrite(reg_handle_, nullptr, 3, desc);
}

void EtwProvider::EventPrefetchPrediction(std::string_view target_path, float confidence, std::string_view model_type) {
    if (!IsEnabled()) return;
    EVENT_DATA_DESCRIPTOR desc[3];
    EventDataDescCreate(&desc[0], target_path.data(), static_cast<ULONG>(target_path.size()));
    EventDataDescCreate(&desc[1], &confidence, sizeof(confidence));
    EventDataDescCreate(&desc[2], model_type.data(), static_cast<ULONG>(model_type.size()));
    EventWrite(reg_handle_, nullptr, 3, desc);
}

void EtwProvider::EventCacheHit(std::string_view path, std::string_view cache_layer) {
    if (!IsEnabled()) return;
    EVENT_DATA_DESCRIPTOR desc[2];
    EventDataDescCreate(&desc[0], path.data(), static_cast<ULONG>(path.size()));
    EventDataDescCreate(&desc[1], cache_layer.data(), static_cast<ULONG>(cache_layer.size()));
    EventWrite(reg_handle_, nullptr, 2, desc);
}

void EtwProvider::EventCacheMiss(std::string_view path) {
    if (!IsEnabled()) return;
    EVENT_DATA_DESCRIPTOR desc[1];
    EventDataDescCreate(&desc[0], path.data(), static_cast<ULONG>(path.size()));
    EventWrite(reg_handle_, nullptr, 1, desc);
}

void EtwProvider::EventQueueDepth(uint32_t active_hydrations, uint32_t queued_prefetches) {
    if (!IsEnabled()) return;
    EVENT_DATA_DESCRIPTOR desc[2];
    EventDataDescCreate(&desc[0], &active_hydrations, sizeof(active_hydrations));
    EventDataDescCreate(&desc[1], &queued_prefetches, sizeof(queued_prefetches));
    EventWrite(reg_handle_, nullptr, 2, desc);
}

} // namespace kraken::telemetry
