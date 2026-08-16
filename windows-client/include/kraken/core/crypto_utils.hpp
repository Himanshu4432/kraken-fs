#pragma once

#include <string>
#include <string_view>
#include <vector>
#include <span>
#include <cstdint>

namespace kraken::crypto {

// Computes SHA-256 hash of arbitrary byte buffer, returned as 64-character lowercase hex string
[[nodiscard]] std::string Sha256Hex(std::span<const uint8_t> data);
[[nodiscard]] std::string Sha256Hex(std::string_view data);

// Computes SHA-256 raw 32 bytes
[[nodiscard]] std::vector<uint8_t> Sha256Raw(std::span<const uint8_t> data);

// Hex encoding / decoding helpers
[[nodiscard]] std::string ToHex(std::span<const uint8_t> data);
[[nodiscard]] std::vector<uint8_t> FromHex(std::string_view hex_str);

// Secure zeroing of sensitive buffers
void SecureZero(void* ptr, size_t len);

} // namespace kraken::crypto
