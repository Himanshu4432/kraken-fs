#pragma once

#include "kraken/core/result.hpp"
#include <string>
#include <string_view>
#include <vector>
#include <span>
#include <cstdint>

namespace kraken::security {

// DPAPI Credential Vault for encrypting auth tokens, credentials, and TLS cert keys
class DpapiVault {
public:
    enum class Scope {
        CurrentUser,
        LocalMachine
    };

    // Encrypts plaintext bytes using Windows DPAPI (CryptProtectData)
    [[nodiscard]] static Result<std::vector<uint8_t>> ProtectData(
        std::span<const uint8_t> plaintext,
        std::string_view description = "KrakenFS Secret",
        std::span<const uint8_t> optional_entropy = {},
        Scope scope = Scope::CurrentUser
    );

    // Decrypts ciphertext bytes using Windows DPAPI (CryptUnprotectData)
    [[nodiscard]] static Result<std::vector<uint8_t>> UnprotectData(
        std::span<const uint8_t> ciphertext,
        std::span<const uint8_t> optional_entropy = {},
        Scope scope = Scope::CurrentUser
    );

    // Convenience string encryption / decryption returning Base64/Hex
    [[nodiscard]] static Result<std::string> EncryptSecretString(
        std::string_view secret,
        std::string_view description = "KrakenFS Auth Token"
    );

    [[nodiscard]] static Result<std::string> DecryptSecretString(
        std::string_view encrypted_hex
    );
};

} // namespace kraken::security
