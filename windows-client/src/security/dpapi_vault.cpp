#include "kraken/security/dpapi_vault.hpp"
#include "kraken/core/crypto_utils.hpp"
#include "kraken/core/path_utils.hpp"
#include <windows.h>
#include <wincrypt.h>

namespace kraken::security {

Result<std::vector<uint8_t>> DpapiVault::ProtectData(
    std::span<const uint8_t> plaintext,
    std::string_view description,
    std::span<const uint8_t> optional_entropy,
    Scope scope
) {
    if (plaintext.empty()) {
        return std::vector<uint8_t>{};
    }

    DATA_BLOB data_in;
    data_in.pbData = const_cast<BYTE*>(plaintext.data());
    data_in.cbData = static_cast<DWORD>(plaintext.size());

    DATA_BLOB entropy_blob;
    DATA_BLOB* p_entropy = nullptr;
    if (!optional_entropy.empty()) {
        entropy_blob.pbData = const_cast<BYTE*>(optional_entropy.data());
        entropy_blob.cbData = static_cast<DWORD>(optional_entropy.size());
        p_entropy = &entropy_blob;
    }

    std::wstring desc_w = path_utils::Utf8ToUtf16(description);
    DWORD flags = (scope == Scope::LocalMachine) ? CRYPTPROTECT_LOCAL_MACHINE : 0;
    flags |= CRYPTPROTECT_UI_FORBIDDEN;

    DATA_BLOB data_out;
    if (!CryptProtectData(&data_in, desc_w.c_str(), p_entropy, nullptr, nullptr, flags, &data_out)) {
        return Status(KrakenError::DpapiEncryptionFailed, "CryptProtectData failed with error " + std::to_string(GetLastError()));
    }

    std::vector<uint8_t> ciphertext(data_out.pbData, data_out.pbData + data_out.cbData);
    LocalFree(data_out.pbData);

    return ciphertext;
}

Result<std::vector<uint8_t>> DpapiVault::UnprotectData(
    std::span<const uint8_t> ciphertext,
    std::span<const uint8_t> optional_entropy,
    Scope scope
) {
    if (ciphertext.empty()) {
        return std::vector<uint8_t>{};
    }

    DATA_BLOB data_in;
    data_in.pbData = const_cast<BYTE*>(ciphertext.data());
    data_in.cbData = static_cast<DWORD>(ciphertext.size());

    DATA_BLOB entropy_blob;
    DATA_BLOB* p_entropy = nullptr;
    if (!optional_entropy.empty()) {
        entropy_blob.pbData = const_cast<BYTE*>(optional_entropy.data());
        entropy_blob.cbData = static_cast<DWORD>(optional_entropy.size());
        p_entropy = &entropy_blob;
    }

    DWORD flags = (scope == Scope::LocalMachine) ? CRYPTPROTECT_LOCAL_MACHINE : 0;
    flags |= CRYPTPROTECT_UI_FORBIDDEN;

    DATA_BLOB data_out;
    LPWSTR p_desc = nullptr;
    if (!CryptUnprotectData(&data_in, &p_desc, p_entropy, nullptr, nullptr, flags, &data_out)) {
        return Status(KrakenError::DpapiDecryptionFailed, "CryptUnprotectData failed with error " + std::to_string(GetLastError()));
    }

    if (p_desc) {
        LocalFree(p_desc);
    }

    std::vector<uint8_t> plaintext(data_out.pbData, data_out.pbData + data_out.cbData);
    crypto::SecureZero(data_out.pbData, data_out.cbData);
    LocalFree(data_out.pbData);

    return plaintext;
}

Result<std::string> DpapiVault::EncryptSecretString(
    std::string_view secret,
    std::string_view description
) {
    std::span<const uint8_t> span_in(reinterpret_cast<const uint8_t*>(secret.data()), secret.size());
    auto cipher_res = ProtectData(span_in, description);
    if (!cipher_res.ok()) {
        return cipher_res.status();
    }
    return crypto::ToHex(cipher_res.value());
}

Result<std::string> DpapiVault::DecryptSecretString(
    std::string_view encrypted_hex
) {
    auto cipher_bytes = crypto::FromHex(encrypted_hex);
    auto plain_res = UnprotectData(cipher_bytes);
    if (!plain_res.ok()) {
        return plain_res.status();
    }
    return std::string(reinterpret_cast<const char*>(plain_res.value().data()), plain_res.value().size());
}

} // namespace kraken::security
