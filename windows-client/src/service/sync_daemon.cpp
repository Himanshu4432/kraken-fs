#include "kraken/service/sync_daemon.hpp"
#include "kraken/core/logger.hpp"
#include "kraken/core/path_utils.hpp"
#include <chrono>

namespace kraken::service {

SyncDaemon::SyncDaemon(ClientConfig config)
    : config_(std::move(config)),
      metadata_store_(std::make_shared<storage::MetadataStore>()),
      transfer_engine_(std::make_shared<transfer::TransferEngine>(config_)),
      sync_root_(std::make_shared<cfapi::CfSyncRoot>(config_.sync_root_path)),
      placeholder_manager_(std::make_shared<cfapi::PlaceholderManager>(config_.sync_root_path)),
      hydration_engine_(std::make_shared<hydration::HydrationEngine>(
          config_, metadata_store_, transfer_engine_, sync_root_, placeholder_manager_)),
      neural_cache_(std::make_shared<neural_cache::NeuralCache>()),
      prefetch_worker_(std::make_shared<neural_cache::PrefetchWorker>(
          config_, neural_cache_, hydration_engine_)) {}

SyncDaemon::~SyncDaemon() {
    Stop();
}

Status SyncDaemon::Start() {
    if (running_.load()) return Status::OK();

    KRAKEN_LOG_INFO("SyncDaemon", "Initializing KrakenFS Windows Cloud Client...");

    // 1. Open SQLite WAL Metadata Database
    Status db_status = metadata_store_->Open(config_.database_path);
    if (!db_status.ok()) {
        KRAKEN_LOG_ERROR("SyncDaemon", "Failed to open metadata database: {}", db_status.ToString());
        return db_status;
    }

    // 2. Load historical access sequences into NeuralCache
    auto history_res = metadata_store_->GetRecentAccessSequences(500);
    if (history_res.ok()) {
        neural_cache_->TrainFromHistory(history_res.value());
    }

    // 3. Register ETW Provider
    telemetry::EtwProvider::Instance().Register();

    // 4. Start Hydration Engine and connect CfAPI sync root
    Status hyd_status = hydration_engine_->Start();
    if (!hyd_status.ok()) {
        KRAKEN_LOG_ERROR("SyncDaemon", "Failed to start hydration engine: {}", hyd_status.ToString());
        return hyd_status;
    }

    // 5. Start NeuralCache background prefetch worker
    if (config_.enable_neural_cache) {
        prefetch_worker_->Start();
    }

    running_.store(true);
    sync_thread_ = std::thread(&SyncDaemon::BackgroundSyncLoop, this);

    KRAKEN_LOG_INFO("SyncDaemon", "KrakenFS Windows Sync Client is running successfully");
    return Status::OK();
}

void SyncDaemon::Stop() {
    if (!running_.load()) return;
    running_.store(false);

    if (prefetch_worker_) {
        prefetch_worker_->Stop();
    }

    if (hydration_engine_) {
        hydration_engine_->Stop();
    }

    if (sync_thread_.joinable()) {
        sync_thread_.join();
    }

    if (metadata_store_) {
        (void)metadata_store_->CheckpointWal();
        metadata_store_->Close();
    }

    telemetry::EtwProvider::Instance().Unregister();
    KRAKEN_LOG_INFO("SyncDaemon", "KrakenFS Windows Sync Client stopped");
}

Status SyncDaemon::SynchronizeRemoteMetadata() {
    KRAKEN_LOG_INFO("SyncDaemon", "Synchronizing metadata from KrakenFS Filer: {}", config_.filer_endpoint);
    
    network::KrakenHttpClient client;
    if (!config_.auth_token.empty()) {
        client.SetBearerToken(config_.auth_token);
    }

    auto resp_res = client.Get(config_.filer_endpoint + "/");
    if (!resp_res.ok()) {
        return resp_res.status();
    }

    const auto& resp = resp_res.value();
    if (resp.status_code != 200) {
        return Status(KrakenError::FilerError, "Filer directory list returned status " + std::to_string(resp.status_code));
    }

    // Parse returned children from JSON
    // e.g. {"children":[{"fid":"1,0000000000000001,00001234","is_dir":false,"name":"sample.txt"}],"path":"/"}
    std::string_view body = resp.body.as_string_view();
    size_t children_pos = body.find("\"children\":[");
    if (children_pos == std::string_view::npos) {
        return Status::OK();
    }

    size_t array_start = children_pos + 11;
    size_t array_end = body.find(']', array_start);
    if (array_end == std::string_view::npos) return Status::OK();

    std::string_view children_str = body.substr(array_start + 1, array_end - array_start - 1);
    
    // Parse entries
    size_t pos = 0;
    while (pos < children_str.size()) {
        size_t obj_start = children_str.find('{', pos);
        if (obj_start == std::string_view::npos) break;
        size_t obj_end = children_str.find('}', obj_start);
        if (obj_end == std::string_view::npos) break;

        std::string_view obj = children_str.substr(obj_start, obj_end - obj_start + 1);
        pos = obj_end + 1;

        // Extract name
        size_t name_k = obj.find("\"name\":\"");
        if (name_k == std::string_view::npos) continue;
        size_t name_start = name_k + 8;
        size_t name_end = obj.find('\"', name_start);
        if (name_end == std::string_view::npos) continue;
        std::string name(obj.substr(name_start, name_end - name_start));

        // Extract is_dir
        bool is_dir = (obj.find("\"is_dir\":true") != std::string_view::npos);

        // Extract fid
        std::string fid;
        size_t fid_k = obj.find("\"fid\":\"");
        if (fid_k != std::string_view::npos) {
            size_t fid_start = fid_k + 7;
            size_t fid_end = obj.find('\"', fid_start);
            if (fid_end != std::string_view::npos) {
                fid = std::string(obj.substr(fid_start, fid_end - fid_start));
            }
        }

        FileMetadata md;
        md.path = "/" + name;
        md.local_relative_path = path_utils::Utf8ToUtf16(name);
        md.type = is_dir ? EntryType::Directory : EntryType::File;
        md.fid = fid;
        md.sync_state = SyncState::Unhydrated;

        (void)metadata_store_->PutMetadata(md);
        (void)placeholder_manager_->CreatePlaceholder(md);
    }

    return Status::OK();
}

void SyncDaemon::BackgroundSyncLoop() {
    // Initial sync
    (void)SynchronizeRemoteMetadata();

    while (running_.load()) {
        // Sleep for 10 seconds between periodic background metadata syncs
        for (int i = 0; i < 100 && running_.load(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }

        if (running_.load()) {
            (void)SynchronizeRemoteMetadata();
        }
    }
}

} // namespace kraken::service
