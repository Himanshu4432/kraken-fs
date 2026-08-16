#include "kraken/network/http_client.hpp"
#include "kraken/core/logger.hpp"
#include "kraken/core/path_utils.hpp"
#include <windows.h>
#include <winhttp.h>

#pragma comment(lib, "winhttp.lib")

namespace kraken::network {

namespace {

struct ParsedUrl {
    std::wstring host;
    INTERNET_PORT port{INTERNET_DEFAULT_HTTP_PORT};
    std::wstring path;
    bool is_https{false};
};

std::optional<ParsedUrl> ParseUrl(std::string_view url_str) {
    std::wstring wurl = path_utils::Utf8ToUtf16(url_str);
    
    URL_COMPONENTS url_comp{};
    url_comp.dwStructSize = sizeof(url_comp);
    url_comp.dwSchemeLength = static_cast<DWORD>(-1);
    url_comp.dwHostNameLength = static_cast<DWORD>(-1);
    url_comp.dwUrlPathLength = static_cast<DWORD>(-1);
    url_comp.dwExtraInfoLength = static_cast<DWORD>(-1);

    if (!WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &url_comp)) {
        return std::nullopt;
    }

    ParsedUrl parsed;
    parsed.host = std::wstring(url_comp.lpszHostName, url_comp.dwHostNameLength);
    parsed.port = url_comp.nPort;
    parsed.is_https = (url_comp.nScheme == INTERNET_SCHEME_HTTPS);

    std::wstring path_part = (url_comp.dwUrlPathLength > 0) ? std::wstring(url_comp.lpszUrlPath, url_comp.dwUrlPathLength) : L"/";
    std::wstring extra_part = (url_comp.dwExtraInfoLength > 0) ? std::wstring(url_comp.lpszExtraInfo, url_comp.dwExtraInfoLength) : L"";
    parsed.path = path_part + extra_part;

    return parsed;
}

} // namespace

class KrakenHttpClient::Impl {
public:
    Impl() {
        session_ = WinHttpOpen(
            L"KrakenFS-Windows-Client/1.0",
            WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
            WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS,
            0
        );

        if (session_) {
            // Enable TLS 1.2 and TLS 1.3
            DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | 0x00000800 /* TLS 1.3 */;
            WinHttpSetOption(session_, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
            SetTimeout(30000);
        }
    }

    ~Impl() {
        if (session_) {
            WinHttpCloseHandle(session_);
            session_ = nullptr;
        }
    }

    void SetTimeout(uint32_t ms) {
        timeout_ms_ = ms;
        if (session_) {
            WinHttpSetTimeouts(session_, timeout_ms_, timeout_ms_, timeout_ms_, timeout_ms_);
        }
    }

    void SetBearerToken(std::string_view token) {
        token_ = token;
    }

    void SetClientCert(std::wstring_view thumbprint) {
        cert_thumbprint_ = thumbprint;
    }

    void SetVerifyTls(bool verify) {
        verify_tls_ = verify;
    }

    Result<HttpResponse> ExecuteRequest(
        std::wstring_view verb,
        std::string_view url_str,
        const ByteBuffer* body_payload,
        std::string_view content_type,
        const std::wstring& extra_headers,
        const ProgressCallback& progress_cb,
        const std::atomic<bool>* cancel_token
    ) {
        if (!session_) {
            return Status(KrakenError::ConnectionFailed, "WinHTTP session initialization failed");
        }

        auto parsed_opt = ParseUrl(url_str);
        if (!parsed_opt) {
            return Status(KrakenError::InvalidArguments, "Invalid URL format: " + std::string(url_str));
        }

        const auto& parsed = *parsed_opt;

        HINTERNET connect = WinHttpConnect(session_, parsed.host.c_str(), parsed.port, 0);
        if (!connect) {
            return Status(KrakenError::ConnectionFailed, "WinHttpConnect failed to " + path_utils::Utf16ToUtf8(parsed.host));
        }

        DWORD flags = parsed.is_https ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET request = WinHttpOpenRequest(
            connect,
            verb.data(),
            parsed.path.c_str(),
            nullptr,
            WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES,
            flags
        );

        if (!request) {
            WinHttpCloseHandle(connect);
            return Status(KrakenError::ConnectionFailed, "WinHttpOpenRequest failed");
        }

        if (parsed.is_https && !verify_tls_) {
            DWORD sec_flags = SECURITY_FLAG_IGNORE_UNKNOWN_CA |
                              SECURITY_FLAG_IGNORE_CERT_DATE_INVALID |
                              SECURITY_FLAG_IGNORE_CERT_CN_INVALID |
                              SECURITY_FLAG_IGNORE_CERT_WRONG_USAGE;
            WinHttpSetOption(request, WINHTTP_OPTION_SECURITY_FLAGS, &sec_flags, sizeof(sec_flags));
        }

        // Build headers
        std::wstring headers = extra_headers;
        if (!content_type.empty()) {
            headers += L"Content-Type: " + path_utils::Utf8ToUtf16(content_type) + L"\r\n";
        }
        if (!token_.empty()) {
            headers += L"Authorization: Bearer " + path_utils::Utf8ToUtf16(token_) + L"\r\n";
        }

        const void* payload_ptr = body_payload ? body_payload->data() : nullptr;
        DWORD payload_size = body_payload ? static_cast<DWORD>(body_payload->size()) : 0;

        BOOL send_ok = WinHttpSendRequest(
            request,
            headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(),
            static_cast<DWORD>(headers.size()),
            const_cast<void*>(payload_ptr),
            payload_size,
            payload_size,
            0
        );

        if (!send_ok) {
            DWORD err = GetLastError();
            WinHttpCloseHandle(request);
            WinHttpCloseHandle(connect);
            return Status(KrakenError::ConnectionFailed, "WinHttpSendRequest failed with error " + std::to_string(err));
        }

        if (!WinHttpReceiveResponse(request, nullptr)) {
            DWORD err = GetLastError();
            WinHttpCloseHandle(request);
            WinHttpCloseHandle(connect);
            return Status(KrakenError::NetworkTimeout, "WinHttpReceiveResponse failed with error " + std::to_string(err));
        }

        // Query status code
        DWORD status_code = 0;
        DWORD code_size = sizeof(status_code);
        WinHttpQueryHeaders(
            request,
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX,
            &status_code,
            &code_size,
            WINHTTP_NO_HEADER_INDEX
        );

        // Query Content-Length
        DWORD content_length = 0;
        DWORD cl_size = sizeof(content_length);
        WinHttpQueryHeaders(
            request,
            WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX,
            &content_length,
            &cl_size,
            WINHTTP_NO_HEADER_INDEX
        );

        HttpResponse response;
        response.status_code = static_cast<int>(status_code);
        response.content_length = content_length;

        // Read response body streamingly
        DWORD bytes_available = 0;
        uint64_t total_read = 0;

        while (WinHttpQueryDataAvailable(request, &bytes_available) && bytes_available > 0) {
            if (cancel_token && cancel_token->load()) {
                WinHttpCloseHandle(request);
                WinHttpCloseHandle(connect);
                return Status(KrakenError::TransferCancelled, "HTTP transfer cancelled by caller");
            }

            std::vector<uint8_t> chunk(bytes_available);
            DWORD bytes_read = 0;
            if (WinHttpReadData(request, chunk.data(), bytes_available, &bytes_read) && bytes_read > 0) {
                response.body.append(chunk.data(), bytes_read);
                total_read += bytes_read;

                if (progress_cb) {
                    if (!progress_cb(total_read, content_length > 0 ? content_length : total_read)) {
                        WinHttpCloseHandle(request);
                        WinHttpCloseHandle(connect);
                        return Status(KrakenError::TransferCancelled, "Transfer cancelled via progress callback");
                    }
                }
            }
        }

        WinHttpCloseHandle(request);
        WinHttpCloseHandle(connect);

        return response;
    }

private:
    HINTERNET session_{nullptr};
    uint32_t timeout_ms_{30000};
    std::string token_;
    std::wstring cert_thumbprint_;
    bool verify_tls_{true};
};

KrakenHttpClient::KrakenHttpClient() : pimpl_(std::make_unique<Impl>()) {}
KrakenHttpClient::~KrakenHttpClient() = default;

void KrakenHttpClient::SetTimeoutMs(uint32_t timeout_ms) {
    pimpl_->SetTimeout(timeout_ms);
}

void KrakenHttpClient::SetBearerToken(std::string_view token) {
    pimpl_->SetBearerToken(token);
}

void KrakenHttpClient::SetClientCertificateThumbprint(std::wstring_view thumbprint) {
    pimpl_->SetClientCert(thumbprint);
}

void KrakenHttpClient::SetTlsVerification(bool verify) {
    pimpl_->SetVerifyTls(verify);
}

Result<HttpResponse> KrakenHttpClient::Get(
    std::string_view url,
    const ProgressCallback& progress_cb,
    const std::atomic<bool>* cancel_token
) {
    return pimpl_->ExecuteRequest(L"GET", url, nullptr, "", L"", progress_cb, cancel_token);
}

Result<HttpResponse> KrakenHttpClient::Post(
    std::string_view url,
    const ByteBuffer& payload,
    std::string_view content_type
) {
    return pimpl_->ExecuteRequest(L"POST", url, &payload, content_type, L"", nullptr, nullptr);
}

Result<HttpResponse> KrakenHttpClient::Delete(std::string_view url) {
    return pimpl_->ExecuteRequest(L"DELETE", url, nullptr, "", L"", nullptr, nullptr);
}

Result<HttpResponse> KrakenHttpClient::DownloadRange(
    std::string_view url,
    uint64_t start_offset,
    uint64_t length,
    const ProgressCallback& progress_cb,
    const std::atomic<bool>* cancel_token
) {
    std::wstring range_header = L"Range: bytes=" + std::to_wstring(start_offset) + L"-" + std::to_wstring(start_offset + length - 1) + L"\r\n";
    return pimpl_->ExecuteRequest(L"GET", url, nullptr, "", range_header, progress_cb, cancel_token);
}

} // namespace kraken::network
