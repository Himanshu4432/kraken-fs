#include "kraken/core/types.hpp"
#include <sstream>
#include <iomanip>

namespace kraken {

std::string FileId::ToString() const {
    std::ostringstream oss;
    oss << volume_id << ","
        << std::hex << std::setfill('0') << std::setw(16) << file_key << ","
        << std::setw(8) << cookie;
    return oss.str();
}

std::optional<FileId> FileId::Parse(std::string_view fid_str) {
    if (fid_str.empty()) return std::nullopt;

    size_t first_comma = fid_str.find(',');
    if (first_comma == std::string_view::npos) return std::nullopt;

    size_t second_comma = fid_str.find(',', first_comma + 1);
    if (second_comma == std::string_view::npos) return std::nullopt;

    std::string vol_str(fid_str.substr(0, first_comma));
    std::string key_str(fid_str.substr(first_comma + 1, second_comma - first_comma - 1));
    std::string cookie_str(fid_str.substr(second_comma + 1));

    try {
        FileId fid;
        fid.volume_id = static_cast<uint32_t>(std::stoul(vol_str, nullptr, 10));
        fid.file_key = std::stoull(key_str, nullptr, 16);
        fid.cookie = static_cast<uint32_t>(std::stoul(cookie_str, nullptr, 16));
        return fid;
    } catch (...) {
        return std::nullopt;
    }
}

} // namespace kraken
