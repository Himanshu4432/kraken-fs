#pragma once

#include "kraken/core/result.hpp"
#include "kraken/core/buffer.hpp"
#include "kraken/core/types.hpp"
#include <string>
#include <string_view>
#include <vector>
#include <functional>
#include <atomic>

namespace kraken::network {

struct HttpResponse {
    int status_code{0};
    std::string content_type;
    uint64_t content_length{0};
    ByteBuffer body;
};

// Progress callback: (bytes_transferred, total_bytes) -> should_continue
using ProgressCallback = std::function<bool(uint64_t transferred, uint64_t total)>;

class KrakenHttpClient {
public:
    KrakenHttpClient();
    ~KrakenHttpClient();

    // Configure connection settings
    void SetTimeoutMs(uint32_t timeout_ms);
    void SetBearerToken(std::string_view token);
    void SetClientCertificateThumbprint(std::wstring_view thumbprint);
    void SetTlsVerification(bool verify);

    // Standard HTTP methods
    [[nodiscard]] Result<HttpResponse> Get(
        std::string_view url,
        const ProgressCallback& progress_cb = nullptr,
        const std::atomic<bool>* cancel_token = nullptr
    );

    [[nodiscard]] Result<HttpResponse> Post(
        std::string_view url,
        const ByteBuffer& payload,
        std::string_view content_type = "application/json"
    );

    [[nodiscard]] Result<HttpResponse> Delete(
        std::string_view url
    );

    // Range-based streaming download for chunked hydration
    [[nodiscard]] Result<HttpResponse> DownloadRange(
        std::string_view url,
        uint64_t start_offset,
        uint64_t length,
        const ProgressCallback& progress_cb = nullptr,
        const std::atomic<bool>* cancel_token = nullptr
    );

private:
    class Impl;
    std::unique_ptr<Impl> pimpl_;
};

} // namespace kraken::network
