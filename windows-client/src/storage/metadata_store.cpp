#include "kraken/storage/metadata_store.hpp"
#include "kraken/core/logger.hpp"
#include "kraken/core/path_utils.hpp"
#include "sqlite3.h"
#include <chrono>
#include <cstring>

namespace kraken::storage {

class MetadataStore::Impl {
public:
    Impl() = default;
    ~Impl() {
        Close();
    }

    Status Open(std::wstring_view db_path) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (db_) {
            return Status::OK();
        }

        std::string db_path_utf8 = path_utils::Utf16ToUtf8(db_path);
        int rc = sqlite3_open_v2(
            db_path_utf8.c_str(),
            &db_,
            SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_WAL,
            nullptr
        );

        if (rc != SQLITE_OK || !db_) {
            std::string err_msg = db_ ? sqlite3_errmsg(db_) : "Failed to allocate SQLite handle";
            return Status(KrakenError::DatabaseError, "Failed to open SQLite database: " + err_msg);
        }

        // Set busy timeout for WAL concurrency
        sqlite3_busy_timeout(db_, 5000);

        // Execute WAL pragmas and schema creation
        const char* schema_sql =
            "PRAGMA journal_mode = WAL;\n"
            "PRAGMA synchronous = NORMAL;\n"
            "PRAGMA foreign_keys = ON;\n"
            "CREATE TABLE IF NOT EXISTS metadata (\n"
            "    path TEXT PRIMARY KEY NOT NULL,\n"
            "    local_rel_path TEXT NOT NULL,\n"
            "    is_dir INTEGER NOT NULL,\n"
            "    size_bytes INTEGER NOT NULL,\n"
            "    fid TEXT NOT NULL,\n"
            "    sha256_hash TEXT NOT NULL,\n"
            "    sync_state INTEGER NOT NULL,\n"
            "    created_time_ns INTEGER NOT NULL,\n"
            "    modified_time_ns INTEGER NOT NULL,\n"
            "    last_sync_time_ns INTEGER NOT NULL,\n"
            "    version INTEGER NOT NULL DEFAULT 1,\n"
            "    flags INTEGER NOT NULL DEFAULT 0\n"
            ");\n"
            "CREATE INDEX IF NOT EXISTS idx_metadata_state ON metadata(sync_state);\n"
            "CREATE TABLE IF NOT EXISTS access_sequence (\n"
            "    id INTEGER PRIMARY KEY AUTOINCREMENT,\n"
            "    path TEXT NOT NULL,\n"
            "    prev_path TEXT NOT NULL,\n"
            "    timestamp_ns INTEGER NOT NULL,\n"
            "    process_name TEXT NOT NULL,\n"
            "    access_type INTEGER NOT NULL\n"
            ");\n"
            "CREATE INDEX IF NOT EXISTS idx_access_prev ON access_sequence(prev_path);\n";

        char* err_str = nullptr;
        rc = sqlite3_exec(db_, schema_sql, nullptr, nullptr, &err_str);
        if (rc != SQLITE_OK) {
            std::string err = err_str ? err_str : "Unknown schema creation error";
            sqlite3_free(err_str);
            sqlite3_close(db_);
            db_ = nullptr;
            return Status(KrakenError::DatabaseError, "Failed to initialize database schema: " + err);
        }

        KRAKEN_LOG_INFO("MetadataStore", "SQLite WAL Metadata store opened successfully");
        return Status::OK();
    }

    void Close() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (db_) {
            sqlite3_close(db_);
            db_ = nullptr;
        }
    }

    bool IsOpen() const noexcept {
        return db_ != nullptr;
    }

    Status PutMetadata(const FileMetadata& md) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!db_) return Status(KrakenError::DatabaseError, "Database not open");

        const char* sql =
            "INSERT OR REPLACE INTO metadata ("
            "path, local_rel_path, is_dir, size_bytes, fid, sha256_hash, "
            "sync_state, created_time_ns, modified_time_ns, last_sync_time_ns, version, flags"
            ") VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?);";

        sqlite3_stmt* stmt = nullptr;
        int rc = sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr);
        if (rc != SQLITE_OK) {
            return Status(KrakenError::DatabaseError, sqlite3_errmsg(db_));
        }

        std::string local_rel_utf8 = path_utils::Utf16ToUtf8(md.local_relative_path);

        sqlite3_bind_text(stmt, 1, md.path.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, local_rel_utf8.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 3, md.type == EntryType::Directory ? 1 : 0);
        sqlite3_bind_int64(stmt, 4, static_cast<sqlite3_int64>(md.size_bytes));
        sqlite3_bind_text(stmt, 5, md.fid.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 6, md.sha256_hash.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 7, static_cast<int>(md.sync_state));
        sqlite3_bind_int64(stmt, 8, md.created_time_ns);
        sqlite3_bind_int64(stmt, 9, md.modified_time_ns);
        sqlite3_bind_int64(stmt, 10, md.last_sync_time_ns);
        sqlite3_bind_int(stmt, 11, static_cast<int>(md.version));
        sqlite3_bind_int(stmt, 12, static_cast<int>(md.flags));

        rc = sqlite3_step(stmt);
        sqlite3_finalize(stmt);

        if (rc != SQLITE_DONE) {
            return Status(KrakenError::DatabaseError, sqlite3_errmsg(db_));
        }

        return Status::OK();
    }

    Result<FileMetadata> GetMetadata(std::string_view virtual_path) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!db_) return Status(KrakenError::DatabaseError, "Database not open");

        const char* sql =
            "SELECT path, local_rel_path, is_dir, size_bytes, fid, sha256_hash, "
            "sync_state, created_time_ns, modified_time_ns, last_sync_time_ns, version, flags "
            "FROM metadata WHERE path = ?;";

        sqlite3_stmt* stmt = nullptr;
        int rc = sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr);
        if (rc != SQLITE_OK) {
            return Status(KrakenError::DatabaseError, sqlite3_errmsg(db_));
        }

        std::string norm_path = path_utils::NormalizeVirtualPath(virtual_path);
        sqlite3_bind_text(stmt, 1, norm_path.c_str(), -1, SQLITE_TRANSIENT);

        rc = sqlite3_step(stmt);
        if (rc == SQLITE_ROW) {
            FileMetadata md = ReadRow(stmt);
            sqlite3_finalize(stmt);
            return md;
        }

        sqlite3_finalize(stmt);
        return Status(KrakenError::FileNotFound, "Metadata not found for path: " + norm_path);
    }

    Status DeleteMetadata(std::string_view virtual_path) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!db_) return Status(KrakenError::DatabaseError, "Database not open");

        const char* sql = "DELETE FROM metadata WHERE path = ?;";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            return Status(KrakenError::DatabaseError, sqlite3_errmsg(db_));
        }

        std::string norm_path = path_utils::NormalizeVirtualPath(virtual_path);
        sqlite3_bind_text(stmt, 1, norm_path.c_str(), -1, SQLITE_TRANSIENT);

        int rc = sqlite3_step(stmt);
        sqlite3_finalize(stmt);

        if (rc != SQLITE_DONE) {
            return Status(KrakenError::DatabaseError, sqlite3_errmsg(db_));
        }

        return Status::OK();
    }

    Result<std::vector<FileMetadata>> GetAllEntries() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!db_) return Status(KrakenError::DatabaseError, "Database not open");

        const char* sql =
            "SELECT path, local_rel_path, is_dir, size_bytes, fid, sha256_hash, "
            "sync_state, created_time_ns, modified_time_ns, last_sync_time_ns, version, flags "
            "FROM metadata;";

        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            return Status(KrakenError::DatabaseError, sqlite3_errmsg(db_));
        }

        std::vector<FileMetadata> entries;
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            entries.push_back(ReadRow(stmt));
        }

        sqlite3_finalize(stmt);
        return entries;
    }

    Result<std::vector<FileMetadata>> ListDirectory(std::string_view parent_virtual_path) {
        auto all_res = GetAllEntries();
        if (!all_res.ok()) return all_res.status();

        std::string norm_parent = path_utils::NormalizeVirtualPath(parent_virtual_path);
        std::vector<FileMetadata> children;

        for (const auto& item : all_res.value()) {
            if (item.path == norm_parent) continue;
            std::string item_parent = path_utils::GetParentVirtualPath(item.path);
            if (item_parent == norm_parent) {
                children.push_back(item);
            }
        }

        return children;
    }

    Status TransitionState(std::string_view virtual_path, SyncState expected, SyncState new_state) {
        auto md_res = GetMetadata(virtual_path);
        if (!md_res.ok()) return md_res.status();

        if (md_res.value().sync_state != expected) {
            return Status(
                KrakenError::StateTransitionInvalid,
                "Expected state " + std::string(SyncStateToString(expected)) +
                " but found " + std::string(SyncStateToString(md_res.value().sync_state))
            );
        }

        return SetSyncState(virtual_path, new_state);
    }

    Status SetSyncState(std::string_view virtual_path, SyncState new_state) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!db_) return Status(KrakenError::DatabaseError, "Database not open");

        const char* sql = "UPDATE metadata SET sync_state = ? WHERE path = ?;";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            return Status(KrakenError::DatabaseError, sqlite3_errmsg(db_));
        }

        std::string norm_path = path_utils::NormalizeVirtualPath(virtual_path);
        sqlite3_bind_int(stmt, 1, static_cast<int>(new_state));
        sqlite3_bind_text(stmt, 2, norm_path.c_str(), -1, SQLITE_TRANSIENT);

        int rc = sqlite3_step(stmt);
        sqlite3_finalize(stmt);

        if (rc != SQLITE_DONE) {
            return Status(KrakenError::DatabaseError, sqlite3_errmsg(db_));
        }

        return Status::OK();
    }

    Status LogFileAccess(
        std::string_view current_path,
        std::string_view previous_path,
        std::string_view process_name,
        uint32_t access_type
    ) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!db_) return Status(KrakenError::DatabaseError, "Database not open");

        const char* sql =
            "INSERT INTO access_sequence (path, prev_path, timestamp_ns, process_name, access_type) "
            "VALUES (?, ?, ?, ?, ?);";

        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            return Status(KrakenError::DatabaseError, sqlite3_errmsg(db_));
        }

        int64_t now_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::system_clock::now().time_since_epoch()
        ).count();

        std::string cur_norm = path_utils::NormalizeVirtualPath(current_path);
        std::string prev_norm = path_utils::NormalizeVirtualPath(previous_path);

        sqlite3_bind_text(stmt, 1, cur_norm.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, prev_norm.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt, 3, now_ns);
        sqlite3_bind_text(stmt, 4, process_name.data(), static_cast<int>(process_name.size()), SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 5, static_cast<int>(access_type));

        int rc = sqlite3_step(stmt);
        sqlite3_finalize(stmt);

        if (rc != SQLITE_DONE) {
            return Status(KrakenError::DatabaseError, sqlite3_errmsg(db_));
        }

        return Status::OK();
    }

    Result<std::vector<std::pair<std::string, std::string>>> GetRecentAccessSequences(size_t limit) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!db_) return Status(KrakenError::DatabaseError, "Database not open");

        const char* sql = "SELECT path, prev_path, timestamp_ns, process_name, access_type FROM access_sequence ORDER BY id DESC LIMIT ?;";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            return Status(KrakenError::DatabaseError, sqlite3_errmsg(db_));
        }

        sqlite3_bind_int(stmt, 1, static_cast<int>(limit));

        std::vector<std::pair<std::string, std::string>> seqs;
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            const char* cur = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
            const char* prev = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
            if (cur && prev && strlen(prev) > 0) {
                seqs.emplace_back(prev, cur);
            }
        }

        sqlite3_finalize(stmt);
        return seqs;
    }

    Status BeginTransaction() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!db_) return Status(KrakenError::DatabaseError, "Database not open");
        return (sqlite3_exec(db_, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr) == SQLITE_OK)
            ? Status::OK()
            : Status(KrakenError::DatabaseError, sqlite3_errmsg(db_));
    }

    Status CommitTransaction() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!db_) return Status(KrakenError::DatabaseError, "Database not open");
        return (sqlite3_exec(db_, "COMMIT;", nullptr, nullptr, nullptr) == SQLITE_OK)
            ? Status::OK()
            : Status(KrakenError::DatabaseError, sqlite3_errmsg(db_));
    }

    Status RollbackTransaction() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!db_) return Status(KrakenError::DatabaseError, "Database not open");
        return (sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr) == SQLITE_OK)
            ? Status::OK()
            : Status(KrakenError::DatabaseError, sqlite3_errmsg(db_));
    }

    Status CheckpointWal() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!db_) return Status(KrakenError::DatabaseError, "Database not open");
        return (sqlite3_exec(db_, "PRAGMA wal_checkpoint(TRUNCATE);", nullptr, nullptr, nullptr) == SQLITE_OK)
            ? Status::OK()
            : Status(KrakenError::DatabaseError, sqlite3_errmsg(db_));
    }

private:
    FileMetadata ReadRow(sqlite3_stmt* stmt) {
        FileMetadata md;
        md.path = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        std::string local_utf8 = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
        md.local_relative_path = path_utils::Utf8ToUtf16(local_utf8);
        md.type = (sqlite3_column_int(stmt, 2) == 1) ? EntryType::Directory : EntryType::File;
        md.size_bytes = static_cast<uint64_t>(sqlite3_column_int64(stmt, 3));
        md.fid = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 4));
        md.sha256_hash = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 5));
        md.sync_state = static_cast<SyncState>(sqlite3_column_int(stmt, 6));
        md.created_time_ns = sqlite3_column_int64(stmt, 7);
        md.modified_time_ns = sqlite3_column_int64(stmt, 8);
        md.last_sync_time_ns = sqlite3_column_int64(stmt, 9);
        md.version = static_cast<uint32_t>(sqlite3_column_int(stmt, 10));
        md.flags = static_cast<uint32_t>(sqlite3_column_int(stmt, 11));
        return md;
    }

    sqlite3* db_{nullptr};
    std::mutex mutex_;
};

MetadataStore::MetadataStore() : pimpl_(std::make_unique<Impl>()) {}
MetadataStore::~MetadataStore() = default;

Status MetadataStore::Open(std::wstring_view db_path) {
    return pimpl_->Open(db_path);
}

void MetadataStore::Close() {
    pimpl_->Close();
}

bool MetadataStore::IsOpen() const noexcept {
    return pimpl_->IsOpen();
}

Status MetadataStore::PutMetadata(const FileMetadata& metadata) {
    return pimpl_->PutMetadata(metadata);
}

Result<FileMetadata> MetadataStore::GetMetadata(std::string_view virtual_path) {
    return pimpl_->GetMetadata(virtual_path);
}

Status MetadataStore::DeleteMetadata(std::string_view virtual_path) {
    return pimpl_->DeleteMetadata(virtual_path);
}

Result<std::vector<FileMetadata>> MetadataStore::ListDirectory(std::string_view parent_virtual_path) {
    return pimpl_->ListDirectory(parent_virtual_path);
}

Result<std::vector<FileMetadata>> MetadataStore::GetAllEntries() {
    return pimpl_->GetAllEntries();
}

Status MetadataStore::TransitionState(std::string_view virtual_path, SyncState expected_state, SyncState new_state) {
    return pimpl_->TransitionState(virtual_path, expected_state, new_state);
}

Status MetadataStore::SetSyncState(std::string_view virtual_path, SyncState new_state) {
    return pimpl_->SetSyncState(virtual_path, new_state);
}

Status MetadataStore::LogFileAccess(
    std::string_view current_path,
    std::string_view previous_path,
    std::string_view process_name,
    uint32_t access_type
) {
    return pimpl_->LogFileAccess(current_path, previous_path, process_name, access_type);
}

Result<std::vector<std::pair<std::string, std::string>>> MetadataStore::GetRecentAccessSequences(size_t limit) {
    return pimpl_->GetRecentAccessSequences(limit);
}

Status MetadataStore::BeginTransaction() {
    return pimpl_->BeginTransaction();
}

Status MetadataStore::CommitTransaction() {
    return pimpl_->CommitTransaction();
}

Status MetadataStore::RollbackTransaction() {
    return pimpl_->RollbackTransaction();
}

Status MetadataStore::CheckpointWal() {
    return pimpl_->CheckpointWal();
}

} // namespace kraken::storage
