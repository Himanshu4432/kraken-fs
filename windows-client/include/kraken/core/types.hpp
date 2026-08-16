#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include <chrono>
#include <optional>
#include <memory>

namespace kraken {

// File ID parsed structure corresponding to KrakenFS "VolumeID,FileKey,Cookie"
struct FileId {
    uint32_t volume_id{0};
    uint64_t file_key{0};
    uint32_t cookie{0};

    [[nodiscard]] std::string ToString() const;
    [[nodiscard]] static std::optional<FileId> Parse(std::string_view fid_str);
    
    bool operator==(const FileId& other) const = default;
};

// Node type in the KrakenFS namespace
enum class EntryType : uint8_t {
    File = 0,
    Directory = 1
};

// Sync and Hydration lifecycle states (atomic transitions in SQLite)
enum class SyncState : uint8_t {
    Unhydrated = 0,      // Pure placeholder (0 bytes on disk)
    Hydrating = 1,       // Hydration stream in progress
    Hydrated = 2,        // Fully populated on disk and in-sync
    Dirty = 3,           // Modified locally, pending upload
    Syncing = 4,         // Uploading to KrakenFS
    Dehydrating = 5,     // Dehydration in progress
    Error = 6            // Failed state, retry pending
};

[[nodiscard]] inline const char* SyncStateToString(SyncState state) {
    switch (state) {
        case SyncState::Unhydrated: return "UNHYDRATED";
        case SyncState::Hydrating: return "HYDRATING";
        case SyncState::Hydrated: return "HYDRATED";
        case SyncState::Dirty: return "DIRTY";
        case SyncState::Syncing: return "SYNCING";
        case SyncState::Dehydrating: return "DEHYDRATING";
        case SyncState::Error: return "ERROR";
        default: return "UNKNOWN";
    }
}

// Metadata representation for local cache and cloud files
struct FileMetadata {
    std::string path;                   // Virtual relative path e.g. "/docs/report.pdf"
    std::wstring local_relative_path;   // Local relative wide path e.g. L"docs\\report.pdf"
    EntryType type{EntryType::File};
    uint64_t size_bytes{0};
    std::string fid;                    // KrakenFS FileID string
    std::string sha256_hash;            // Content verification hash
    SyncState sync_state{SyncState::Unhydrated};
    int64_t created_time_ns{0};
    int64_t modified_time_ns{0};
    int64_t last_sync_time_ns{0};
    uint32_t version{1};
    uint32_t flags{0};
};

// Chunk transfer specification
struct ChunkInfo {
    uint64_t chunk_index{0};
    uint64_t offset{0};
    uint64_t length{0};
    std::string sha256_checksum;
    bool is_completed{false};
};

// Configuration profile for the Windows Sync Client
struct ClientConfig {
    std::wstring sync_root_path{L"C:\\KrakenFS"};
    std::wstring database_path{L"C:\\KrakenFS_Metadata\\kraken_sync.db"};
    std::string filer_endpoint{"http://localhost:8888"};
    std::string master_endpoint{"http://localhost:9333"};
    std::string auth_token;
    
    // Transfer parameters
    uint32_t chunk_size_bytes{4 * 1024 * 1024}; // 4 MB chunks
    uint32_t max_concurrent_downloads{4};
    uint32_t max_retry_attempts{5};
    uint32_t initial_retry_backoff_ms{200};
    uint32_t max_retry_backoff_ms{10000};
    
    // NeuralCache parameters
    bool enable_neural_cache{true};
    float prefetch_confidence_threshold{0.65f};
    size_t max_prefetch_queue_depth{16};
    size_t max_cached_memory_bytes{256 * 1024 * 1024}; // 256 MB
    bool pause_on_metered_network{true};
    
    // TLS / Security
    bool use_tls{false};
    bool verify_tls_certs{true};
    std::wstring client_cert_thumbprint;
};

} // namespace kraken
