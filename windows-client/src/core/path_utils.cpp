#include "kraken/core/path_utils.hpp"
#include <algorithm>
#include <windows.h>

namespace kraken::path_utils {

std::string NormalizeVirtualPath(std::string_view path) {
    if (path.empty()) return "/";

    std::string norm;
    norm.reserve(path.size() + 1);

    if (path.front() != '/') {
        norm.push_back('/');
    }

    bool last_was_slash = (norm.back() == '/');
    for (char c : path) {
        if (c == '\\' || c == '/') {
            if (!last_was_slash) {
                norm.push_back('/');
                last_was_slash = true;
            }
        } else {
            norm.push_back(c);
            last_was_slash = false;
        }
    }

    if (norm.size() > 1 && norm.back() == '/') {
        norm.pop_back();
    }

    return norm;
}

std::wstring VirtualToLocalRelative(std::string_view virtual_path) {
    std::string norm = NormalizeVirtualPath(virtual_path);
    if (norm == "/" || norm.empty()) return L"";

    // Strip leading slash
    std::string rel = (norm.front() == '/') ? norm.substr(1) : norm;
    
    // Convert forward slashes to backslashes
    for (char& c : rel) {
        if (c == '/') c = '\\';
    }

    return Utf8ToUtf16(rel);
}

std::string LocalRelativeToVirtual(std::wstring_view local_rel_path) {
    std::string utf8 = Utf16ToUtf8(local_rel_path);
    for (char& c : utf8) {
        if (c == '\\') c = '/';
    }
    return NormalizeVirtualPath(utf8);
}

std::wstring CombinePath(const std::wstring& root, const std::wstring& rel_path) {
    if (rel_path.empty()) return root;
    
    std::filesystem::path r(root);
    std::filesystem::path p(rel_path);
    return (r / p).wstring();
}

std::string GetParentVirtualPath(std::string_view virtual_path) {
    std::string norm = NormalizeVirtualPath(virtual_path);
    if (norm == "/" || norm.empty()) return "/";

    size_t last_slash = norm.rfind('/');
    if (last_slash == 0) return "/";
    if (last_slash == std::string::npos) return "/";

    return norm.substr(0, last_slash);
}

std::string GetFilename(std::string_view virtual_path) {
    std::string norm = NormalizeVirtualPath(virtual_path);
    if (norm == "/" || norm.empty()) return "";

    size_t last_slash = norm.rfind('/');
    if (last_slash == std::string::npos) return norm;

    return norm.substr(last_slash + 1);
}

std::wstring Utf8ToUtf16(std::string_view utf8_str) {
    if (utf8_str.empty()) return L"";

    int len = MultiByteToWideChar(CP_UTF8, 0, utf8_str.data(), static_cast<int>(utf8_str.size()), nullptr, 0);
    if (len <= 0) return L"";

    std::wstring result(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8_str.data(), static_cast<int>(utf8_str.size()), result.data(), len);
    return result;
}

std::string Utf16ToUtf8(std::wstring_view utf16_str) {
    if (utf16_str.empty()) return "";

    int len = WideCharToMultiByte(CP_UTF8, 0, utf16_str.data(), static_cast<int>(utf16_str.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return "";

    std::string result(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, utf16_str.data(), static_cast<int>(utf16_str.size()), result.data(), len, nullptr, nullptr);
    return result;
}

} // namespace kraken::path_utils
