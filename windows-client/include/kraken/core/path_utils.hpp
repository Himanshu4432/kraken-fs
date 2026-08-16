#pragma once

#include <string>
#include <string_view>
#include <vector>
#include <filesystem>

namespace kraken::path_utils {

// Normalizes a virtual Unix-style KrakenFS path (e.g. "/docs/sub/report.pdf")
[[nodiscard]] std::string NormalizeVirtualPath(std::string_view path);

// Converts virtual path to local wide relative path (e.g. "/a/b.txt" -> L"a\\b.txt")
[[nodiscard]] std::wstring VirtualToLocalRelative(std::string_view virtual_path);

// Converts local relative wide path to virtual path (e.g. L"a\\b.txt" -> "/a/b.txt")
[[nodiscard]] std::string LocalRelativeToVirtual(std::wstring_view local_rel_path);

// Combines sync root with relative path
[[nodiscard]] std::wstring CombinePath(const std::wstring& root, const std::wstring& rel_path);

// Extracts parent directory path
[[nodiscard]] std::string GetParentVirtualPath(std::string_view virtual_path);

// Extracts filename from virtual path
[[nodiscard]] std::string GetFilename(std::string_view virtual_path);

// String encoding conversions (UTF-8 <-> UTF-16)
[[nodiscard]] std::wstring Utf8ToUtf16(std::string_view utf8_str);
[[nodiscard]] std::string Utf16ToUtf8(std::wstring_view utf16_str);

} // namespace kraken::path_utils
