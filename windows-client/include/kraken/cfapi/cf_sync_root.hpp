#pragma once

#include "kraken/core/result.hpp"
#include "kraken/core/types.hpp"
#include "kraken/cfapi/cf_types.hpp"
#include <string>
#include <string_view>
#include <memory>

namespace kraken::cfapi {

class CfSyncRoot {
public:
    explicit CfSyncRoot(std::wstring_view sync_root_path);
    ~CfSyncRoot();

    // Register sync root with Windows Cloud Files Shell Provider
    [[nodiscard]] Status RegisterProvider(
        std::wstring_view provider_name = L"KrakenFS Cloud Provider",
        std::wstring_view provider_version = L"1.0.0"
    );

    // Unregister sync root from Windows
    [[nodiscard]] Status UnregisterProvider();

    // Connect sync root with callback table
    [[nodiscard]] Status Connect(
        const CF_CALLBACK_REGISTRATION* callback_table,
        void* callback_context
    );

    // Disconnect sync root
    [[nodiscard]] Status Disconnect();

    [[nodiscard]] bool IsConnected() const noexcept {
        return connection_key_ != nullptr && connection_key_ != INVALID_HANDLE_VALUE;
    }

    [[nodiscard]] CF_CONNECTION_KEY GetConnectionKey() const noexcept {
        return connection_key_;
    }

    [[nodiscard]] const std::wstring& GetSyncRootPath() const noexcept {
        return sync_root_path_;
    }

    // Windows Shell Sync Root Registry registration (StorageProviderSyncRootManager)
    [[nodiscard]] Status RegisterShellFolder(
        std::wstring_view display_name = L"KrakenFS",
        std::wstring_view icon_path = L"imageres.dll,-1043"
    );
    [[nodiscard]] Status UnregisterShellFolder();

private:
    std::wstring sync_root_path_;
    CF_CONNECTION_KEY connection_key_{nullptr};
};

} // namespace kraken::cfapi
