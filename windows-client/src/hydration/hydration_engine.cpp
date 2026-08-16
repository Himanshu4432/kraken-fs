#include "kraken/hydration/hydration_engine.hpp"
#include "kraken/core/logger.hpp"
#include "kraken/core/path_utils.hpp"
#include "kraken/core/crypto_utils.hpp"
#include <fstream>
#include <chrono>

namespace kraken::hydration {

namespace {

typedef HRESULT (WINAPI *pfnCfExecute)(
    const CF_OPERATION_INFO *OpInfo,
    CF_OPERATION_PARAMETERS *OpParams
);

pfnCfExecute GetCfExecute() {
    static HMODULE h = LoadLibraryW(L"cfsapi.dll");
    if (!h) return nullptr;
    return reinterpret_cast<pfnCfExecute>(GetProcAddress(h, "CfExecute"));
}

// Global bridge callbacks
void CALLBACK FetchDataCallback(const CF_CALLBACK_INFO* info, const CF_CALLBACK_PARAMETERS* params) {
    if (info && info->CallbackContext) {
        auto* engine = reinterpret_cast<HydrationEngine*>(info->CallbackContext);
        engine->OnFetchData(info, params);
    }
}

void CALLBACK CancelFetchDataCallback(const CF_CALLBACK_INFO* info, const CF_CALLBACK_PARAMETERS* params) {
    if (info && info->CallbackContext) {
        auto* engine = reinterpret_cast<HydrationEngine*>(info->CallbackContext);
        engine->OnCancelFetchData(info, params);
    }
}

void CALLBACK FetchPlaceholdersCallback(const CF_CALLBACK_INFO* info, const CF_CALLBACK_PARAMETERS* params) {
    if (info && info->CallbackContext) {
        auto* engine = reinterpret_cast<HydrationEngine*>(info->CallbackContext);
        engine->OnFetchPlaceholders(info, params);
    }
}

void CALLBACK DehydrateCallback(const CF_CALLBACK_INFO* info, const CF_CALLBACK_PARAMETERS* params) {
    if (info && info->CallbackContext) {
        auto* engine = reinterpret_cast<HydrationEngine*>(info->CallbackContext);
        engine->OnDehydrate(info, params);
    }
}

static const CF_CALLBACK_REGISTRATION s_callback_table[] = {
    { CF_CALLBACK_TYPE_FETCH_DATA, FetchDataCallback },
    { CF_CALLBACK_TYPE_CANCEL_FETCH_DATA, CancelFetchDataCallback },
    { CF_CALLBACK_TYPE_FETCH_PLACEHOLDERS, FetchPlaceholdersCallback },
    { CF_CALLBACK_TYPE_NOTIFY_DEHYDRATE, DehydrateCallback },
    CF_CALLBACK_REGISTRATION_END
};

} // namespace

HydrationEngine::HydrationEngine(
    const ClientConfig& config,
    std::shared_ptr<storage::MetadataStore> metadata_store,
    std::shared_ptr<transfer::TransferEngine> transfer_engine,
    std::shared_ptr<cfapi::CfSyncRoot> sync_root,
    std::shared_ptr<cfapi::PlaceholderManager> placeholder_manager
) : config_(config),
    metadata_store_(std::move(metadata_store)),
    transfer_engine_(std::move(transfer_engine)),
    sync_root_(std::move(sync_root)),
    placeholder_manager_(std::move(placeholder_manager)) {}

HydrationEngine::~HydrationEngine() {
    Stop();
}

Status HydrationEngine::Start() {
    if (running_.load()) return Status::OK();

    Status reg_status = sync_root_->RegisterProvider();
    if (!reg_status.ok()) {
        KRAKEN_LOG_WARN("HydrationEngine", "Sync root provider registration returned: {}", reg_status.ToString());
    }

    Status conn_status = sync_root_->Connect(s_callback_table, this);
    if (!conn_status.ok()) {
        return conn_status;
    }

    running_.store(true);
    KRAKEN_LOG_INFO("HydrationEngine", "Hydration engine started successfully");
    return Status::OK();
}

void HydrationEngine::Stop() {
    if (!running_.load()) return;
    running_.store(false);

    {
        std::lock_guard<std::mutex> lock(transfers_mutex_);
        for (auto& [_, transfer] : active_transfers_) {
            transfer->cancel_flag.store(true);
        }
        active_transfers_.clear();
    }

    (void)sync_root_->Disconnect();
    KRAKEN_LOG_INFO("HydrationEngine", "Hydration engine stopped");
}

size_t HydrationEngine::GetActiveHydrationCount() const noexcept {
    return active_transfers_.size();
}

void HydrationEngine::CancelHydration(std::string_view virtual_path) {
    std::string norm = path_utils::NormalizeVirtualPath(virtual_path);
    std::lock_guard<std::mutex> lock(transfers_mutex_);
    auto it = active_transfers_.find(norm);
    if (it != active_transfers_.end()) {
        it->second->cancel_flag.store(true);
    }
}

Status HydrationEngine::HydrateFile(std::string_view virtual_path, const std::atomic<bool>* cancel_token) {
    std::string norm_path = path_utils::NormalizeVirtualPath(virtual_path);
    auto md_res = metadata_store_->GetMetadata(norm_path);
    if (!md_res.ok()) {
        return md_res.status();
    }

    const auto& md = md_res.value();
    if (md.sync_state == SyncState::Hydrated && placeholder_manager_->IsHydrated(norm_path)) {
        return Status::OK(); // Already hydrated
    }

    (void)metadata_store_->SetSyncState(norm_path, SyncState::Hydrating);

    // Download content from KrakenFS
    auto dl_res = transfer_engine_->DownloadFile(
        config_.filer_endpoint,
        norm_path,
        md.size_bytes,
        md.sha256_hash,
        nullptr,
        cancel_token
    );

    if (!dl_res.ok()) {
        (void)metadata_store_->SetSyncState(norm_path, SyncState::Error);
        return dl_res.status();
    }

    // Write content to local file
    std::wstring local_full = path_utils::CombinePath(config_.sync_root_path, md.local_relative_path);
    std::ofstream ofs(std::filesystem::path(local_full), std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        (void)metadata_store_->SetSyncState(norm_path, SyncState::Error);
        return Status(KrakenError::AccessDenied, "Cannot open local file for hydration write");
    }

    const auto& buffer = dl_res.value();
    ofs.write(reinterpret_cast<const char*>(buffer.data()), buffer.size());
    ofs.close();

    (void)placeholder_manager_->SetInSync(norm_path);
    (void)metadata_store_->SetSyncState(norm_path, SyncState::Hydrated);

    KRAKEN_LOG_INFO("HydrationEngine", "Successfully hydrated: {} ({} bytes)", norm_path, buffer.size());
    return Status::OK();
}

void HydrationEngine::OnFetchData(const CF_CALLBACK_INFO* callback_info, const CF_CALLBACK_PARAMETERS* callback_params) {
    if (!callback_info || !callback_params) return;

    std::wstring rel_path(callback_info->NormalizedPath ? callback_info->NormalizedPath : L"");
    std::string virtual_path = path_utils::LocalRelativeToVirtual(rel_path);
    
    KRAKEN_LOG_INFO("HydrationEngine", "CfAPI FetchData request for: {}", virtual_path);

    auto transfer = std::make_shared<ActiveTransfer>();
    transfer->start_time_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()
    ).count();

    {
        std::lock_guard<std::mutex> lock(transfers_mutex_);
        active_transfers_[virtual_path] = transfer;
    }

    auto md_res = metadata_store_->GetMetadata(virtual_path);
    uint64_t file_size = md_res.ok() ? md_res.value().size_bytes : 0;
    std::string expected_sha256 = md_res.ok() ? md_res.value().sha256_hash : "";

    auto dl_res = transfer_engine_->DownloadFile(
        config_.filer_endpoint,
        virtual_path,
        file_size,
        expected_sha256,
        nullptr,
        &transfer->cancel_flag
    );

    auto pfnExec = GetCfExecute();
    if (pfnExec && callback_info->ConnectionKey) {
        CF_OPERATION_INFO op_info{};
        op_info.StructSize = sizeof(op_info);
        op_info.Type = CF_OPERATION_TYPE_TRANSFER_DATA;
        op_info.ConnectionKey = callback_info->ConnectionKey;
        op_info.TransferKey = callback_info->TransferKey;
        op_info.RequestKey = &callback_info->RequestKey;

        CF_OPERATION_PARAMETERS op_params{};
        op_params.ParamSize = sizeof(op_params);

        if (dl_res.ok()) {
            const auto& buf = dl_res.value();
            op_params.TransferData.Flags = CF_OPERATION_TRANSFER_DATA_FLAG_NONE;
            op_params.TransferData.CompletionStatus = S_OK;
            op_params.TransferData.Buffer = buf.data();
            op_params.TransferData.Offset.QuadPart = 0;
            op_params.TransferData.Length.QuadPart = static_cast<LONGLONG>(buf.size());
            
            pfnExec(&op_info, &op_params);

            (void)metadata_store_->SetSyncState(virtual_path, SyncState::Hydrated);
            (void)metadata_store_->LogFileAccess(virtual_path, "", "explorer.exe", 0);
        } else {
            op_params.TransferData.CompletionStatus = HRESULT_FROM_WIN32(ERROR_READ_FAULT);
            pfnExec(&op_info, &op_params);
            (void)metadata_store_->SetSyncState(virtual_path, SyncState::Error);
        }
    }

    {
        std::lock_guard<std::mutex> lock(transfers_mutex_);
        active_transfers_.erase(virtual_path);
    }
}

void HydrationEngine::OnCancelFetchData(const CF_CALLBACK_INFO* callback_info, const CF_CALLBACK_PARAMETERS* callback_params) {
    (void)callback_params;
    if (!callback_info) return;

    std::wstring rel_path(callback_info->NormalizedPath ? callback_info->NormalizedPath : L"");
    std::string virtual_path = path_utils::LocalRelativeToVirtual(rel_path);

    KRAKEN_LOG_WARN("HydrationEngine", "FetchData cancelled by OS for: {}", virtual_path);
    CancelHydration(virtual_path);
}

void HydrationEngine::OnFetchPlaceholders(const CF_CALLBACK_INFO* callback_info, const CF_CALLBACK_PARAMETERS* callback_params) {
    (void)callback_params;
    if (!callback_info) return;

    std::wstring rel_path(callback_info->NormalizedPath ? callback_info->NormalizedPath : L"");
    std::string virtual_path = path_utils::LocalRelativeToVirtual(rel_path);

    KRAKEN_LOG_INFO("HydrationEngine", "FetchPlaceholders request for dir: {}", virtual_path);
    auto children_res = metadata_store_->ListDirectory(virtual_path);
    if (children_res.ok()) {
        (void)placeholder_manager_->CreatePlaceholdersBatch(children_res.value());
    }
}

void HydrationEngine::OnDehydrate(const CF_CALLBACK_INFO* callback_info, const CF_CALLBACK_PARAMETERS* callback_params) {
    (void)callback_params;
    if (!callback_info) return;

    std::wstring rel_path(callback_info->NormalizedPath ? callback_info->NormalizedPath : L"");
    std::string virtual_path = path_utils::LocalRelativeToVirtual(rel_path);

    KRAKEN_LOG_INFO("HydrationEngine", "Dehydrate request for: {}", virtual_path);
    (void)metadata_store_->SetSyncState(virtual_path, SyncState::Unhydrated);

    auto pfnExec = GetCfExecute();
    if (pfnExec && callback_info->ConnectionKey) {
        CF_OPERATION_INFO op_info{};
        op_info.StructSize = sizeof(op_info);
        op_info.Type = CF_OPERATION_TYPE_ACK_DEHYDRATE;
        op_info.ConnectionKey = callback_info->ConnectionKey;
        op_info.TransferKey = callback_info->TransferKey;
        op_info.RequestKey = &callback_info->RequestKey;

        CF_OPERATION_PARAMETERS op_params{};
        op_params.ParamSize = sizeof(op_params);
        op_params.AckDehydrate.CompletionStatus = S_OK;

        pfnExec(&op_info, &op_params);
    }
}

} // namespace kraken::hydration
