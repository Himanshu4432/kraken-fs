#pragma once

#include "kraken/storage/metadata_store.hpp"
#include <string>
#include <string_view>
#include <vector>
#include <memory>
#include <mutex>
#include <deque>

namespace kraken::neural_cache {

struct AccessEvent {
    std::string path;
    std::string previous_path;
    int64_t timestamp_ns{0};
    std::string process_name;
};

class SequenceRecorder {
public:
    explicit SequenceRecorder(std::shared_ptr<storage::MetadataStore> metadata_store);
    ~SequenceRecorder() = default;

    // Record a file open event
    void RecordOpen(std::string_view path, std::string_view process_name = "explorer.exe");

    // Get recent sequence history
    [[nodiscard]] std::vector<AccessEvent> GetRecentHistory(size_t limit = 100) const;

    // Last accessed path
    [[nodiscard]] std::string GetLastAccessedPath() const;

private:
    std::shared_ptr<storage::MetadataStore> metadata_store_;
    mutable std::mutex mutex_;
    std::string last_path_;
    std::deque<AccessEvent> in_memory_window_;
};

} // namespace kraken::neural_cache
