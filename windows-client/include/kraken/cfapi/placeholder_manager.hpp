#pragma once

#include "kraken/core/types.hpp"
#include "kraken/core/result.hpp"
#include "kraken/cfapi/cf_types.hpp"
#include <string>
#include <string_view>
#include <vector>

namespace kraken::cfapi {

class PlaceholderManager {
public:
    explicit PlaceholderManager(std::wstring_view sync_root_path);
    ~PlaceholderManager() = default;

    // Create cloud placeholder in Windows Explorer
    [[nodiscard]] Status CreatePlaceholder(const FileMetadata& metadata);

    // Batch create placeholders for directory population
    [[nodiscard]] Status CreatePlaceholdersBatch(const std::vector<FileMetadata>& metadata_list);

    // Dehydrate a file placeholder back to 0 bytes on disk
    [[nodiscard]] Status Dehydrate(std::string_view virtual_path);

    // Set InSync state (turns Explorer icon to green check)
    [[nodiscard]] Status SetInSync(std::string_view virtual_path);

    // Inspect file placeholder status
    [[nodiscard]] bool IsPlaceholder(std::string_view virtual_path) const;
    [[nodiscard]] bool IsHydrated(std::string_view virtual_path) const;

private:
    std::wstring sync_root_path_;
};

} // namespace kraken::cfapi
