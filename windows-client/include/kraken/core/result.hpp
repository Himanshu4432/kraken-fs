#pragma once

#include <string>
#include <string_view>
#include <system_error>
#include <variant>

namespace kraken {

enum class KrakenError : int32_t {
    Success = 0,
    InvalidArguments,
    FileNotFound,
    DirectoryNotFound,
    AccessDenied,
    AlreadyExists,
    NetworkTimeout,
    ConnectionFailed,
    TlsHandshakeFailed,
    AuthenticationFailed,
    HttpError,
    FilerError,
    VolumeError,
    MasterError,
    ChecksumMismatch,
    TransferCancelled,
    TransferAborted,
    DatabaseError,
    DatabaseBusy,
    StateTransitionInvalid,
    CfApiError,
    CfSyncRootNotRegistered,
    CfSyncRootAlreadyConnected,
    PlaceholderCorrupted,
    DehydrationFailed,
    DpapiEncryptionFailed,
    DpapiDecryptionFailed,
    OutOfMemory,
    NotImplemented,
    UnknownError
};

[[nodiscard]] inline std::string_view ErrorToString(KrakenError err) {
    switch (err) {
        case KrakenError::Success: return "Success";
        case KrakenError::InvalidArguments: return "Invalid arguments";
        case KrakenError::FileNotFound: return "File not found";
        case KrakenError::DirectoryNotFound: return "Directory not found";
        case KrakenError::AccessDenied: return "Access denied";
        case KrakenError::AlreadyExists: return "Already exists";
        case KrakenError::NetworkTimeout: return "Network timeout";
        case KrakenError::ConnectionFailed: return "Connection failed";
        case KrakenError::TlsHandshakeFailed: return "TLS handshake failed";
        case KrakenError::AuthenticationFailed: return "Authentication failed";
        case KrakenError::HttpError: return "HTTP error";
        case KrakenError::FilerError: return "Filer error";
        case KrakenError::VolumeError: return "Volume error";
        case KrakenError::MasterError: return "Master error";
        case KrakenError::ChecksumMismatch: return "Checksum mismatch";
        case KrakenError::TransferCancelled: return "Transfer cancelled";
        case KrakenError::TransferAborted: return "Transfer aborted";
        case KrakenError::DatabaseError: return "Database error";
        case KrakenError::DatabaseBusy: return "Database locked/busy";
        case KrakenError::StateTransitionInvalid: return "Invalid state transition";
        case KrakenError::CfApiError: return "Windows Cloud Files API error";
        case KrakenError::CfSyncRootNotRegistered: return "Sync root not registered";
        case KrakenError::CfSyncRootAlreadyConnected: return "Sync root already connected";
        case KrakenError::PlaceholderCorrupted: return "Placeholder file corrupted";
        case KrakenError::DehydrationFailed: return "Dehydration failed";
        case KrakenError::DpapiEncryptionFailed: return "DPAPI encryption failed";
        case KrakenError::DpapiDecryptionFailed: return "DPAPI decryption failed";
        case KrakenError::OutOfMemory: return "Out of memory";
        case KrakenError::NotImplemented: return "Not implemented";
        default: return "Unknown error";
    }
}

class Status {
public:
    Status() : error_(KrakenError::Success) {}
    Status(KrakenError err) : error_(err), message_(ErrorToString(err)) {}
    Status(KrakenError err, std::string msg) : error_(err), message_(std::move(msg)) {}

    [[nodiscard]] bool ok() const noexcept { return error_ == KrakenError::Success; }
    [[nodiscard]] bool is_error() const noexcept { return !ok(); }
    [[nodiscard]] KrakenError code() const noexcept { return error_; }
    [[nodiscard]] const std::string& message() const noexcept { return message_; }

    [[nodiscard]] static Status OK() { return Status(KrakenError::Success); }

    [[nodiscard]] std::string ToString() const {
        if (ok()) return "OK";
        if (message_.empty()) return std::string(ErrorToString(error_));
        return std::string(ErrorToString(error_)) + ": " + message_;
    }

private:
    KrakenError error_{KrakenError::Success};
    std::string message_;
};

template <typename T>
class Result {
public:
    Result(const T& value) : data_(value), status_(Status::OK()) {}
    Result(T&& value) : data_(std::move(value)), status_(Status::OK()) {}
    Result(Status status) : status_(std::move(status)) {}
    Result(KrakenError err) : status_(err) {}
    Result(KrakenError err, std::string msg) : status_(err, std::move(msg)) {}

    [[nodiscard]] bool ok() const noexcept {
        return status_.ok();
    }

    [[nodiscard]] const T& value() const & {
        return std::get<T>(data_);
    }

    [[nodiscard]] T& value() & {
        return std::get<T>(data_);
    }

    [[nodiscard]] T&& value() && {
        return std::get<T>(std::move(data_));
    }

    [[nodiscard]] const Status& status() const noexcept {
        return status_;
    }

    [[nodiscard]] KrakenError error() const noexcept {
        return status_.code();
    }

    [[nodiscard]] const std::string& error_message() const noexcept {
        return status_.message();
    }

private:
    std::variant<std::monostate, T> data_;
    Status status_{Status::OK()};
};

} // namespace kraken
