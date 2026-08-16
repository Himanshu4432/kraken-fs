#include "test_framework.hpp"
#include "kraken/security/dpapi_vault.hpp"

TEST(DpapiSuite, EncryptionDecryptionRoundtrip) {
    std::string secret = "kraken_secret_token_12345!#@";
    
    auto enc_res = kraken::security::DpapiVault::EncryptSecretString(secret, "Test Secret");
    ASSERT_TRUE(enc_res.ok());
    std::string ciphertext_hex = enc_res.value();
    EXPECT_NE(ciphertext_hex, secret);
    EXPECT_FALSE(ciphertext_hex.empty());

    auto dec_res = kraken::security::DpapiVault::DecryptSecretString(ciphertext_hex);
    ASSERT_TRUE(dec_res.ok());
    EXPECT_EQ(dec_res.value(), secret);
}

TEST(DpapiSuite, DecryptionOfCorruptedDataFails) {
    std::string corrupted_hex = "1234567890ABCDEF1234567890ABCDEF";
    auto dec_res = kraken::security::DpapiVault::DecryptSecretString(corrupted_hex);
    EXPECT_FALSE(dec_res.ok());
}
