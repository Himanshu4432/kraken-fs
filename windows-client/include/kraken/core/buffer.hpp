#pragma once

#include <cstdint>
#include <vector>
#include <span>
#include <cstring>
#include <string_view>
#include <memory>

namespace kraken {

// Memory buffer wrapper optimized for zero-copy streaming and chunk handling
class ByteBuffer {
public:
    ByteBuffer() = default;
    explicit ByteBuffer(size_t size) : data_(size) {}
    ByteBuffer(const uint8_t* data, size_t size) : data_(data, data + size) {}
    ByteBuffer(const char* data, size_t size) : data_(reinterpret_cast<const uint8_t*>(data), reinterpret_cast<const uint8_t*>(data) + size) {}
    explicit ByteBuffer(std::string_view str) : ByteBuffer(str.data(), str.size()) {}

    [[nodiscard]] uint8_t* data() noexcept { return data_.data(); }
    [[nodiscard]] const uint8_t* data() const noexcept { return data_.data(); }
    [[nodiscard]] size_t size() const noexcept { return data_.size(); }
    [[nodiscard]] bool empty() const noexcept { return data_.empty(); }

    void resize(size_t new_size) { data_.resize(new_size); }
    void reserve(size_t capacity) { data_.reserve(capacity); }
    void clear() noexcept { data_.clear(); }

    void append(const uint8_t* src, size_t len) {
        data_.insert(data_.end(), src, src + len);
    }
    
    void append(const ByteBuffer& other) {
        append(other.data(), other.size());
    }

    [[nodiscard]] std::span<uint8_t> as_span() noexcept {
        return std::span<uint8_t>(data_.data(), data_.size());
    }

    [[nodiscard]] std::span<const uint8_t> as_span() const noexcept {
        return std::span<const uint8_t>(data_.data(), data_.size());
    }

    [[nodiscard]] std::string_view as_string_view() const noexcept {
        return std::string_view(reinterpret_cast<const char*>(data_.data()), data_.size());
    }

    [[nodiscard]] std::vector<uint8_t>& raw_vector() noexcept { return data_; }
    [[nodiscard]] const std::vector<uint8_t>& raw_vector() const noexcept { return data_; }

private:
    std::vector<uint8_t> data_;
};

} // namespace kraken
