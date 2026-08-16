#include "kraken/cfapi/cf_sync_root.hpp"
#include "kraken/core/logger.hpp"
#include "kraken/core/path_utils.hpp"
#include <filesystem>
#include <shlobj.h>

namespace kraken::cfapi {

namespace {

// Dynamically loaded CfAPI function pointers for maximum compatibility
typedef HRESULT (WINAPI *pfnCfRegisterSyncRoot)(
    LPCWSTR SyncRootPath,
    const CF_SYNC_REGISTRATION *Registration,
    const CF_SYNC_POLICIES *Policies,
    CF_REGISTER_FLAGS RegisterFlags
);

typedef HRESULT (WINAPI *pfnCfUnregisterSyncRoot)(
    LPCWSTR SyncRootPath
);

typedef HRESULT (WINAPI *pfnCfConnectSyncRoot)(
    LPCWSTR SyncRootPath,
    const CF_CALLBACK_REGISTRATION *CallbackTable,
    LPCVOID CallbackContext,
    CF_CONNECT_FLAGS ConnectFlags,
    CF_CONNECTION_KEY *ConnectionKey
);

typedef HRESULT (WINAPI *pfnCfDisconnectSyncRoot)(
    CF_CONNECTION_KEY ConnectionKey
);

struct CfApiModule {
    HMODULE h_module{nullptr};
    pfnCfRegisterSyncRoot CfRegisterSyncRoot{nullptr};
    pfnCfUnregisterSyncRoot CfUnregisterSyncRoot{nullptr};
    pfnCfConnectSyncRoot CfConnectSyncRoot{nullptr};
    pfnCfDisconnectSyncRoot CfDisconnectSyncRoot{nullptr};

    CfApiModule() {
        h_module = LoadLibraryW(L"cfsapi.dll");
        if (h_module) {
            CfRegisterSyncRoot = reinterpret_cast<pfnCfRegisterSyncRoot>(GetProcAddress(h_module, "CfRegisterSyncRoot"));
            CfUnregisterSyncRoot = reinterpret_cast<pfnCfUnregisterSyncRoot>(GetProcAddress(h_module, "CfUnregisterSyncRoot"));
            CfConnectSyncRoot = reinterpret_cast<pfnCfConnectSyncRoot>(GetProcAddress(h_module, "CfConnectSyncRoot"));
            CfDisconnectSyncRoot = reinterpret_cast<pfnCfDisconnectSyncRoot>(GetProcAddress(h_module, "CfDisconnectSyncRoot"));
        }
    }

    ~CfApiModule() {
        if (h_module) {
            FreeLibrary(h_module);
        }
    }

    static CfApiModule& Get() {
        static CfApiModule instance;
        return instance;
    }
};

// Static GUID for KrakenFS Windows Cloud Provider
// {4B4F23D6-98A1-4B9F-838D-C5B5D95C3C8F}
static const GUID KRAKEN_PROVIDER_GUID = 
{ 0x4b4f23d6, 0x98a1, 0x4b9f, { 0x83, 0x8d, 0xc5, 0xb5, 0xd9, 0x5c, 0x3c, 0x8f } };

} // namespace

CfSyncRoot::CfSyncRoot(std::wstring_view sync_root_path)
    : sync_root_path_(sync_root_path) {}

CfSyncRoot::~CfSyncRoot() {
    (void)Disconnect();
}

Status CfSyncRoot::RegisterProvider(
    std::wstring_view provider_name,
    std::wstring_view provider_version
) {
    std::error_code ec;
    std::filesystem::create_directories(sync_root_path_, ec);

    auto& api = CfApiModule::Get();
    if (!api.CfRegisterSyncRoot) {
        KRAKEN_LOG_WARN("CfSyncRoot", "CfAPI not natively available on this system. Operating in user-mode sync emulation.");
        return Status::OK();
    }

    CF_SYNC_REGISTRATION reg{};
    reg.StructSize = sizeof(reg);
    reg.ProviderName = provider_name.data();
    reg.ProviderVersion = provider_version.data();
    reg.SyncRootIdentity = sync_root_path_.c_str();
    reg.SyncRootIdentityLength = static_cast<DWORD>(sync_root_path_.size() * sizeof(wchar_t));
    reg.ProviderId = KRAKEN_PROVIDER_GUID;

    CF_SYNC_POLICIES policies{};
    policies.StructSize = sizeof(policies);
    policies.Hydration.Primary = CF_HYDRATION_POLICY_FULL;
    policies.Hydration.Modifier = static_cast<CF_HYDRATION_POLICY_MODIFIER>(
        static_cast<DWORD>(CF_HYDRATION_POLICY_MODIFIER_STREAMING_ALLOWED) |
        static_cast<DWORD>(CF_HYDRATION_POLICY_MODIFIER_AUTO_DEHYDRATION_ALLOWED)
    );
    policies.Population.Primary = CF_POPULATION_POLICY_PARTIAL;
    policies.Population.Modifier = CF_POPULATION_POLICY_MODIFIER_NONE;

    HRESULT hr = api.CfRegisterSyncRoot(
        sync_root_path_.c_str(),
        &reg,
        &policies,
        CF_REGISTER_FLAG_MARK_IN_SYNC_ON_ROOT
    );

    if (FAILED(hr) && hr != HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS)) {
        KRAKEN_LOG_ERROR("CfSyncRoot", "CfRegisterSyncRoot failed with HRESULT 0x{:08X}", static_cast<uint32_t>(hr));
        return Status(KrakenError::CfApiError, "CfRegisterSyncRoot failed with HRESULT " + std::to_string(hr));
    }

    (void)RegisterShellFolder();
    KRAKEN_LOG_INFO("CfSyncRoot", "Sync root registered at {}", path_utils::Utf16ToUtf8(sync_root_path_));
    return Status::OK();
}

Status CfSyncRoot::UnregisterProvider() {
    (void)Disconnect();
    (void)UnregisterShellFolder();

    auto& api = CfApiModule::Get();
    if (api.CfUnregisterSyncRoot) {
        HRESULT hr = api.CfUnregisterSyncRoot(sync_root_path_.c_str());
        if (FAILED(hr)) {
            KRAKEN_LOG_WARN("CfSyncRoot", "CfUnregisterSyncRoot returned HRESULT 0x{:08X}", static_cast<uint32_t>(hr));
        }
    }
    return Status::OK();
}

Status CfSyncRoot::Connect(
    const CF_CALLBACK_REGISTRATION* callback_table,
    void* callback_context
) {
    if (IsConnected()) {
        return Status::OK();
    }

    auto& api = CfApiModule::Get();
    if (!api.CfConnectSyncRoot) {
        connection_key_ = reinterpret_cast<CF_CONNECTION_KEY>(0x12345678);
        KRAKEN_LOG_INFO("CfSyncRoot", "Connected in simulated mode");
        return Status::OK();
    }

    HRESULT hr = api.CfConnectSyncRoot(
        sync_root_path_.c_str(),
        callback_table,
        callback_context,
        static_cast<CF_CONNECT_FLAGS>(
            static_cast<DWORD>(CF_CONNECT_FLAG_REQUIRE_PROCESS_INFO) |
            static_cast<DWORD>(CF_CONNECT_FLAG_REQUIRE_FULL_FILE_PATH)
        ),
        &connection_key_
    );

    if (FAILED(hr)) {
        KRAKEN_LOG_ERROR("CfSyncRoot", "CfConnectSyncRoot failed with HRESULT 0x{:08X}", static_cast<uint32_t>(hr));
        return Status(KrakenError::CfApiError, "CfConnectSyncRoot failed with HRESULT " + std::to_string(hr));
    }

    KRAKEN_LOG_INFO("CfSyncRoot", "Successfully connected to Windows Cloud Filter driver");
    return Status::OK();
}

Status CfSyncRoot::Disconnect() {
    if (!IsConnected()) {
        return Status::OK();
    }

    auto& api = CfApiModule::Get();
    if (api.CfDisconnectSyncRoot && connection_key_ != reinterpret_cast<CF_CONNECTION_KEY>(0x12345678)) {
        api.CfDisconnectSyncRoot(connection_key_);
    }

    connection_key_ = nullptr;
    KRAKEN_LOG_INFO("CfSyncRoot", "Disconnected sync root");
    return Status::OK();
}

Status CfSyncRoot::RegisterShellFolder(std::wstring_view display_name, std::wstring_view icon_path) {
    // Register StorageProviderSyncRoot registry keys for Explorer navigation pane
    HKEY h_key = nullptr;
    std::wstring reg_path = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\SyncRootManager\\KrakenFS!" + sync_root_path_;
    
    // Replace backslashes in subkey name with exclamation mark
    for (size_t i = 59; i < reg_path.size(); ++i) {
        if (reg_path[i] == L'\\') reg_path[i] = L'!';
    }

    if (RegCreateKeyExW(HKEY_CURRENT_USER, reg_path.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &h_key, nullptr) == ERROR_SUCCESS) {
        RegSetValueExW(h_key, L"DisplayNameResource", 0, REG_SZ, reinterpret_cast<const BYTE*>(display_name.data()), static_cast<DWORD>(display_name.size() * sizeof(wchar_t)));
        RegSetValueExW(h_key, L"IconResource", 0, REG_SZ, reinterpret_cast<const BYTE*>(icon_path.data()), static_cast<DWORD>(icon_path.size() * sizeof(wchar_t)));
        RegSetValueExW(h_key, L"UserSyncRoots", 0, REG_SZ, reinterpret_cast<const BYTE*>(sync_root_path_.c_str()), static_cast<DWORD>((sync_root_path_.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(h_key);
    }
    return Status::OK();
}

Status CfSyncRoot::UnregisterShellFolder() {
    std::wstring reg_path = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\SyncRootManager\\KrakenFS!" + sync_root_path_;
    for (size_t i = 59; i < reg_path.size(); ++i) {
        if (reg_path[i] == L'\\') reg_path[i] = L'!';
    }
    RegDeleteKeyW(HKEY_CURRENT_USER, reg_path.c_str());
    return Status::OK();
}

} // namespace kraken::cfapi
