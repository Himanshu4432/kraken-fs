#include "kraken/neural_cache/sequence_recorder.hpp"
#include "kraken/core/path_utils.hpp"
#include <chrono>

namespace kraken::neural_cache {

SequenceRecorder::SequenceRecorder(std::shared_ptr<storage::MetadataStore> metadata_store)
    : metadata_store_(std::move(metadata_store)) {}

void SequenceRecorder::RecordOpen(std::string_view path, std::string_view process_name) {
    std::string norm_path = path_utils::NormalizeVirtualPath(path);
    if (norm_path == "/" || norm_path.empty()) return;

    int64_t now_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::system_clock::now().time_since_epoch()
    ).count();

    std::string prev;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        prev = last_path_;
        last_path_ = norm_path;

        AccessEvent ev;
        ev.path = norm_path;
        ev.previous_path = prev;
        ev.timestamp_ns = now_ns;
        ev.process_name = std::string(process_name);

        in_memory_window_.push_back(ev);
        if (in_memory_window_.size() > 500) {
            in_memory_window_.pop_front();
        }
    }

    if (metadata_store_ && !prev.empty()) {
        (void)metadata_store_->LogFileAccess(norm_path, prev, process_name, 0);
    }
}

std::vector<AccessEvent> SequenceRecorder::GetRecentHistory(size_t limit) const {
    std::lock_guard<std::mutex> lock(mutex_);
    size_t count = std::min(limit, in_memory_window_.size());
    std::vector<AccessEvent> res(in_memory_window_.end() - count, in_memory_window_.end());
    return res;
}

std::string SequenceRecorder::GetLastAccessedPath() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return last_path_;
}

} // namespace kraken::neural_cache
