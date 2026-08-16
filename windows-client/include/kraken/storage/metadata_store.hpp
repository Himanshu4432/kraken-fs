#pragma once

#include "kraken/core/types.hpp"
#include "kraken/core/result.hpp"
#include "kraken/core/buffer.hpp"
#include <string>
#include <string_view>
#include <vector>
#include <memory>
#include <mutex>

namespace kraken::storage {

class MetadataStore {
public:
    MetadataStore();
    ~MetadataStore();

    // Initialize database, enable WAL journal mode, apply migrations
    [[nodiscard]] Status Open(std::wstring_view db_path);
    void Close();

    // File metadata operations
    [[nodiscard]] Status PutMetadata(const FileMetadata& metadata);
    [[nodiscard]] Result<FileMetadata> GetMetadata(std::string_view virtual_path);
    [[nodiscard]] Status DeleteMetadata(std::string_view virtual_path);
    [[nodiscard]] Result<std::vector<FileMetadata>> ListDirectory(std::string_view parent_virtual_path);
    [[nodiscard]] Result<std::vector<FileMetadata>> GetAllEntries();

    // Atomic State Transitions with integrity checks
    [[nodiscard]] Status TransitionState(
        std::string_view virtual_path,
        SyncState expected_state,
        SyncState new_state
    );
    [[nodiscard]] Status SetSyncState(std::string_view virtual_path, SyncState new_state);

    // Access Sequence Logging for NeuralCache training / inference
    [[nodiscard]] Status LogFileAccess(
        std::string_view current_path,
        std::string_view previous_path,
        std::string_view process_name = "explorer.exe",
        uint32_t access_type = 0
    );
    [[nodiscard]] Result<std::vector<std::pair<std::string, std::string>>> GetRecentAccessSequences(size_t limit = 500);

    // Transaction helpers
    [[nodiscard]] Status BeginTransaction();
    [[nodiscard]] Status CommitTransaction();
    [[nodiscard]] Status RollbackTransaction();

    // Database integrity check and WAL checkpoint
    [[nodiscard]] Status CheckpointWal();
    [[nodiscard]] bool IsOpen() const noexcept;

private:
    class Impl;
    std::unique_ptr<Impl> pimpl_;
};

} // namespace kraken::storage
