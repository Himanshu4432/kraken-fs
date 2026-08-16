#pragma once

#include "kraken/core/types.hpp"
#include "kraken/core/result.hpp"
#include "kraken/core/buffer.hpp"
#include "kraken/network/http_client.hpp"
#include <string>
#include <string_view>
#include <vector>
#include <memory>
#include <atomic>
#include <functional>

namespace kraken::transfer {

struct TransferStats {
    uint64_t bytes_transferred{0};
    uint64_t total_bytes{0};
    uint32_t chunks_completed{0};
    uint32_t chunks_total{0};
    uint32_t retry_count{0};
    double elapsed_seconds{0.0};
    double throughput_mb_s{0.0};
};

using TransferProgressCallback = std::function<void(const TransferStats& stats)>;

class TransferEngine {
public:
    explicit TransferEngine(const ClientConfig& config);
    ~TransferEngine();

    // Download a file chunk from KrakenFS volume server with retry, exponential backoff, and checksum check
    [[nodiscard]] Result<ByteBuffer> DownloadChunk(
        std::string_view volume_url,
        const FileId& fid,
        uint64_t offset,
        uint64_t length,
        const std::atomic<bool>* cancel_token = nullptr
    );

    // Stream download full file into a buffer or disk placeholder
    [[nodiscard]] Result<ByteBuffer> DownloadFile(
        std::string_view filer_url,
        std::string_view virtual_path,
        uint64_t file_size,
        const std::string& expected_sha256 = "",
        const TransferProgressCallback& progress_cb = nullptr,
        const std::atomic<bool>* cancel_token = nullptr
    );

    // Upload data to KrakenFS
    [[nodiscard]] Result<FileId> UploadFile(
        std::string_view filer_url,
        std::string_view virtual_path,
        const ByteBuffer& data,
        const std::atomic<bool>* cancel_token = nullptr
    );

    // Calculate exponential backoff delay with full jitter (in milliseconds)
    [[nodiscard]] uint32_t CalculateBackoffMs(uint32_t attempt) const;

private:
    ClientConfig config_;
    std::unique_ptr<network::KrakenHttpClient> http_client_;
};

} // namespace kraken::transfer
