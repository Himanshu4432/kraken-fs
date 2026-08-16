#include "kraken/cfapi/placeholder_manager.hpp"
#include "kraken/core/logger.hpp"
#include "kraken/core/path_utils.hpp"
#include <filesystem>
#include <fstream>
#include <windows.h>

namespace kraken::cfapi {

namespace {

typedef HRESULT (WINAPI *pfnCfCreatePlaceholders)(
    LPCWSTR BaseDirectoryPath,
    CF_PLACEHOLDER_CREATE_INFO *PlaceholderArray,
    DWORD PlaceholderCount,
    CF_PLACEHOLDER_CREATE_FLAGS CreateFlags,
    PDWORD EntriesProcessed
);

typedef HRESULT (WINAPI *pfnCfSetInSyncState)(
    HANDLE FileHandle,
    CF_IN_SYNC_STATE InSyncState,
    CF_SET_IN_SYNC_FLAGS InSyncFlags,
    USN *InSyncUsn
);

typedef HRESULT (WINAPI *pfnCfDehydratePlaceholder)(
    HANDLE FileHandle,
    LARGE_INTEGER StartingOffset,
    LARGE_INTEGER Length,
    CF_DEHYDRATE_FLAGS DehydrateFlags,
    LPOVERLAPPED Overlapped
);

struct PlaceholderApiModule {
    HMODULE h_module{nullptr};
    pfnCfCreatePlaceholders CfCreatePlaceholders{nullptr};
    pfnCfSetInSyncState CfSetInSyncState{nullptr};
    pfnCfDehydratePlaceholder CfDehydratePlaceholder{nullptr};

    PlaceholderApiModule() {
        h_module = LoadLibraryW(L"cfsapi.dll");
        if (h_module) {
            CfCreatePlaceholders = reinterpret_cast<pfnCfCreatePlaceholders>(GetProcAddress(h_module, "CfCreatePlaceholders"));
            CfSetInSyncState = reinterpret_cast<pfnCfSetInSyncState>(GetProcAddress(h_module, "CfSetInSyncState"));
            CfDehydratePlaceholder = reinterpret_cast<pfnCfDehydratePlaceholder>(GetProcAddress(h_module, "CfDehydratePlaceholder"));
        }
    }

    ~PlaceholderApiModule() {
        if (h_module) FreeLibrary(h_module);
    }

    static PlaceholderApiModule& Get() {
        static PlaceholderApiModule instance;
        return instance;
    }
};

} // namespace

PlaceholderManager::PlaceholderManager(std::wstring_view sync_root_path)
    : sync_root_path_(sync_root_path) {}

Status PlaceholderManager::CreatePlaceholder(const FileMetadata& md) {
    return CreatePlaceholdersBatch({md});
}

Status PlaceholderManager::CreatePlaceholdersBatch(const std::vector<FileMetadata>& metadata_list) {
    if (metadata_list.empty()) return Status::OK();

    auto& api = PlaceholderApiModule::Get();

    for (const auto& md : metadata_list) {
        std::wstring full_path = path_utils::CombinePath(sync_root_path_, md.local_relative_path);
        std::filesystem::path parent_dir = std::filesystem::path(full_path).parent_path();
        std::error_code ec;
        std::filesystem::create_directories(parent_dir, ec);

        if (md.type == EntryType::Directory) {
            std::filesystem::create_directories(full_path, ec);
            continue;
        }

        if (api.CfCreatePlaceholders) {
            std::wstring filename = std::filesystem::path(full_path).filename().wstring();
            std::wstring parent_path = parent_dir.wstring();

            CF_PLACEHOLDER_CREATE_INFO info{};
            info.RelativeFileName = filename.c_str();
            info.FsMetadata.FileSize.QuadPart = static_cast<LONGLONG>(md.size_bytes);
            info.FsMetadata.BasicInfo_FileAttributes.dwLowDateTime = FILE_ATTRIBUTE_NORMAL;
            info.FileIdentity = md.path.c_str();
            info.FileIdentityLength = static_cast<DWORD>(md.path.size());
            info.Flags = CF_PLACEHOLDER_CREATE_FLAG_MARK_IN_SYNC;

            DWORD processed = 0;
            HRESULT hr = api.CfCreatePlaceholders(
                parent_path.c_str(),
                &info,
                1,
                CF_PLACEHOLDER_CREATE_FLAG_MARK_IN_SYNC,
                &processed
            );

            if (SUCCEEDED(hr) || hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS)) {
                continue;
            }
            KRAKEN_LOG_WARN("PlaceholderManager", "CfCreatePlaceholders failed with 0x{:08X}, falling back to sparse placeholder", static_cast<uint32_t>(hr));
        }

        // Fallback sparse placeholder creation
        HANDLE hFile = CreateFileW(
            full_path.c_str(),
            GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr,
            CREATE_ALWAYS,
            FILE_ATTRIBUTE_NORMAL | FILE_ATTRIBUTE_OFFLINE,
            nullptr
        );

        if (hFile != INVALID_HANDLE_VALUE) {
            // Set file size without allocating physical disk sectors
            LARGE_INTEGER li;
            li.QuadPart = static_cast<LONGLONG>(md.size_bytes);
            SetFilePointerEx(hFile, li, nullptr, FILE_BEGIN);
            SetEndOfFile(hFile);
            CloseHandle(hFile);
        }
    }

    return Status::OK();
}

Status PlaceholderManager::Dehydrate(std::string_view virtual_path) {
    std::wstring rel_path = path_utils::VirtualToLocalRelative(virtual_path);
    std::wstring full_path = path_utils::CombinePath(sync_root_path_, rel_path);

    auto& api = PlaceholderApiModule::Get();
    if (api.CfDehydratePlaceholder) {
        HANDLE hFile = CreateFileW(
            full_path.c_str(),
            WRITE_OWNER | WRITE_DAC | GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr,
            OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT,
            nullptr
        );

        if (hFile != INVALID_HANDLE_VALUE) {
            LARGE_INTEGER start;
            start.QuadPart = 0;
            LARGE_INTEGER length;
            length.QuadPart = -1;
            HRESULT hr = api.CfDehydratePlaceholder(hFile, start, length, CF_DEHYDRATE_FLAG_NONE, nullptr);
            CloseHandle(hFile);
            if (SUCCEEDED(hr)) {
                return Status::OK();
            }
        }
    }

    // Fallback: truncate to sparse
    HANDLE hFile = CreateFileW(
        full_path.c_str(),
        GENERIC_WRITE,
        FILE_SHARE_READ,
        nullptr,
        TRUNCATE_EXISTING,
        FILE_ATTRIBUTE_OFFLINE,
        nullptr
    );
    if (hFile != INVALID_HANDLE_VALUE) {
        CloseHandle(hFile);
    }
    return Status::OK();
}

Status PlaceholderManager::SetInSync(std::string_view virtual_path) {
    std::wstring rel_path = path_utils::VirtualToLocalRelative(virtual_path);
    std::wstring full_path = path_utils::CombinePath(sync_root_path_, rel_path);

    auto& api = PlaceholderApiModule::Get();
    if (api.CfSetInSyncState) {
        HANDLE hFile = CreateFileW(
            full_path.c_str(),
            WRITE_OWNER | WRITE_DAC | GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr,
            OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT,
            nullptr
        );

        if (hFile != INVALID_HANDLE_VALUE) {
            api.CfSetInSyncState(hFile, CF_IN_SYNC_STATE_IN_SYNC, CF_SET_IN_SYNC_FLAG_NONE, nullptr);
            CloseHandle(hFile);
        }
    }
    return Status::OK();
}

bool PlaceholderManager::IsPlaceholder(std::string_view virtual_path) const {
    std::wstring rel_path = path_utils::VirtualToLocalRelative(virtual_path);
    std::wstring full_path = path_utils::CombinePath(sync_root_path_, rel_path);

    DWORD attrs = GetFileAttributesW(full_path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) return false;

    return (attrs & FILE_ATTRIBUTE_REPARSE_POINT) || (attrs & FILE_ATTRIBUTE_OFFLINE);
}

bool PlaceholderManager::IsHydrated(std::string_view virtual_path) const {
    std::wstring rel_path = path_utils::VirtualToLocalRelative(virtual_path);
    std::wstring full_path = path_utils::CombinePath(sync_root_path_, rel_path);

    DWORD attrs = GetFileAttributesW(full_path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) return false;

    if (attrs & FILE_ATTRIBUTE_OFFLINE) return false;
    return true;
}

} // namespace kraken::cfapi
