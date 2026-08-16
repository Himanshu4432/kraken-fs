#include "kraken/transfer/transfer_engine.hpp"
#include "kraken/core/logger.hpp"
#include "kraken/core/crypto_utils.hpp"
#include "kraken/core/path_utils.hpp"
#include <thread>
#include <random>
#include <sstream>
#include <iomanip>
#include <algorithm>

namespace kraken::transfer {

TransferEngine::TransferEngine(const ClientConfig& config)
    : config_(config),
      http_client_(std::make_unique<network::KrakenHttpClient>()) {
    if (!config_.auth_token.empty()) {
        http_client_->SetBearerToken(config_.auth_token);
    }
    http_client_->SetTlsVerification(config_.verify_tls_certs);
    if (!config_.client_cert_thumbprint.empty()) {
        http_client_->SetClientCertificateThumbprint(config_.client_cert_thumbprint);
    }
}

TransferEngine::~TransferEngine() = default;

uint32_t TransferEngine::CalculateBackoffMs(uint32_t attempt) const {
    if (attempt == 0) return 0;
    
    // Exponential: initial_ms * 2^(attempt - 1)
    uint64_t max_exp = static_cast<uint64_t>(config_.initial_retry_backoff_ms) * (1ULL << std::min(attempt - 1, 10u));
    uint32_t capped = static_cast<uint32_t>(std::min(max_exp, static_cast<uint64_t>(config_.max_retry_backoff_ms)));

    // Full jitter between [initial_ms / 2, capped]
    static thread_local std::mt19937 rng(std::random_device{}());
    std::uniform_int_distribution<uint32_t> dist(config_.initial_retry_backoff_ms / 2, capped);
    return dist(rng);
}

Result<ByteBuffer> TransferEngine::DownloadChunk(
    std::string_view volume_url,
    const FileId& fid,
    uint64_t offset,
    uint64_t length,
    const std::atomic<bool>* cancel_token
) {
    // URL pattern: http://<volume_url>/<volume_id>/<file_key>?cookie=<cookie>
    std::ostringstream oss;
    oss << volume_url;
    if (volume_url.back() != '/') oss << '/';
    oss << fid.volume_id << '/'
        << std::hex << std::setfill('0') << std::setw(16) << fid.file_key
        << "?cookie=" << std::setw(8) << fid.cookie;
    std::string url = oss.str();

    uint32_t attempt = 0;
    while (true) {
        if (cancel_token && cancel_token->load()) {
            return Status(KrakenError::TransferCancelled, "Chunk download cancelled");
        }

        auto resp_res = http_client_->DownloadRange(url, offset, length, nullptr, cancel_token);
        if (resp_res.ok()) {
            const auto& resp = resp_res.value();
            if (resp.status_code == 200 || resp.status_code == 206) {
                return std::move(resp_res.value().body);
            }
        }

        attempt++;
        if (attempt >= config_.max_retry_attempts) {
            KRAKEN_LOG_ERROR("TransferEngine", "Chunk download failed after {} attempts for fid {}", attempt, fid.ToString());
            return Status(KrakenError::NetworkTimeout, "Chunk download exceeded maximum retry attempts");
        }

        uint32_t backoff_ms = CalculateBackoffMs(attempt);
        KRAKEN_LOG_WARN("TransferEngine", "Chunk download retry {}/{} in {} ms for fid {}", attempt, config_.max_retry_attempts, backoff_ms, fid.ToString());
        std::this_thread::sleep_for(std::chrono::milliseconds(backoff_ms));
    }
}

Result<ByteBuffer> TransferEngine::DownloadFile(
    std::string_view filer_url,
    std::string_view virtual_path,
    uint64_t file_size,
    const std::string& expected_sha256,
    const TransferProgressCallback& progress_cb,
    const std::atomic<bool>* cancel_token
) {
    std::string norm_path = path_utils::NormalizeVirtualPath(virtual_path);
    std::string url = std::string(filer_url) + norm_path;

    auto start_time = std::chrono::steady_clock::now();
    uint32_t retry_count = 0;
    uint32_t attempt = 0;

    while (true) {
        if (cancel_token && cancel_token->load()) {
            return Status(KrakenError::TransferCancelled, "File download cancelled");
        }

        auto net_cb = [&](uint64_t transferred, uint64_t total) -> bool {
            if (cancel_token && cancel_token->load()) return false;
            if (progress_cb) {
                TransferStats stats;
                stats.bytes_transferred = transferred;
                stats.total_bytes = total > 0 ? total : file_size;
                stats.retry_count = retry_count;
                auto now = std::chrono::steady_clock::now();
                stats.elapsed_seconds = std::chrono::duration<double>(now - start_time).count();
                if (stats.elapsed_seconds > 0.0) {
                    stats.throughput_mb_s = (stats.bytes_transferred / (1024.0 * 1024.0)) / stats.elapsed_seconds;
                }
                progress_cb(stats);
            }
            return true;
        };

        auto resp_res = http_client_->Get(url, net_cb, cancel_token);
        if (resp_res.ok()) {
            auto& resp = resp_res.value();
            if (resp.status_code == 200) {
                // Verify checksum if provided
                if (!expected_sha256.empty()) {
                    std::string actual_hash = crypto::Sha256Hex(resp.body.as_span());
                    if (actual_hash != expected_sha256) {
                        KRAKEN_LOG_ERROR("TransferEngine", "Checksum mismatch! Expected: {}, Actual: {}", expected_sha256, actual_hash);
                        return Status(KrakenError::ChecksumMismatch, "Downloaded content failed SHA-256 integrity verification");
                    }
                }
                return std::move(resp.body);
            } else if (resp.status_code == 404) {
                return Status(KrakenError::FileNotFound, "File not found on KrakenFS filer: " + norm_path);
            }
        }

        attempt++;
        retry_count++;
        if (attempt >= config_.max_retry_attempts) {
            return Status(KrakenError::NetworkTimeout, "Download failed after max retries: " + norm_path);
        }

        uint32_t backoff = CalculateBackoffMs(attempt);
        KRAKEN_LOG_WARN("TransferEngine", "Download failed for {}, retrying {}/{} after {} ms", norm_path, attempt, config_.max_retry_attempts, backoff);
        std::this_thread::sleep_for(std::chrono::milliseconds(backoff));
    }
}

Result<FileId> TransferEngine::UploadFile(
    std::string_view filer_url,
    std::string_view virtual_path,
    const ByteBuffer& data,
    const std::atomic<bool>* cancel_token
) {
    if (cancel_token && cancel_token->load()) {
        return Status(KrakenError::TransferCancelled, "Upload cancelled");
    }

    std::string norm_path = path_utils::NormalizeVirtualPath(virtual_path);
    std::string url = std::string(filer_url) + norm_path;

    auto resp_res = http_client_->Post(url, data, "application/octet-stream");
    if (!resp_res.ok()) {
        return resp_res.status();
    }

    const auto& resp = resp_res.value();
    if (resp.status_code != 200) {
        return Status(KrakenError::FilerError, "Filer rejected upload with status " + std::to_string(resp.status_code));
    }

    // Parse returned JSON {"status":"ok","fid":"1,0000000000000001,00001234", ...}
    std::string_view body_str = resp.body.as_string_view();
    size_t fid_pos = body_str.find("\"fid\":");
    if (fid_pos == std::string_view::npos) {
        return Status(KrakenError::FilerError, "Upload response missing 'fid' field");
    }

    size_t quote_start = body_str.find('\"', fid_pos + 6);
    if (quote_start == std::string_view::npos) return Status(KrakenError::FilerError, "Malformed FID in response");
    size_t quote_end = body_str.find('\"', quote_start + 1);
    if (quote_end == std::string_view::npos) return Status(KrakenError::FilerError, "Malformed FID in response");

    std::string_view fid_str = body_str.substr(quote_start + 1, quote_end - quote_start - 1);
    auto fid_opt = FileId::Parse(fid_str);
    if (!fid_opt) {
        return Status(KrakenError::FilerError, "Invalid FID parsed from upload response: " + std::string(fid_str));
    }

    return *fid_opt;
}

} // namespace kraken::transfer
