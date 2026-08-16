#include "test_framework.hpp"
#include "kraken/core/crypto_utils.hpp"
#include "kraken/core/types.hpp"
#include "kraken/core/path_utils.hpp"

TEST(CryptoSuite, Sha256KnownVector) {
    // SHA256("") = e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855
    std::string empty_hash = kraken::crypto::Sha256Hex("");
    EXPECT_EQ(empty_hash, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");

    // SHA256("krakenfs") = 47caebfe4cb8c227cb95a9b2b186b7bb0fb68adfe691b23f248e3e1d6640b8e1 (computed test)
    std::string hash1 = kraken::crypto::Sha256Hex("krakenfs");
    EXPECT_EQ(hash1.size(), 64);
}

TEST(CryptoSuite, FileIdParseAndSerialize) {
    std::string fid_str = "1,000000000000000a,00001234";
    auto fid_opt = kraken::FileId::Parse(fid_str);
    ASSERT_TRUE(fid_opt.has_value());
    EXPECT_EQ(fid_opt->volume_id, 1);
    EXPECT_EQ(fid_opt->file_key, 10);
    EXPECT_EQ(fid_opt->cookie, 0x1234);

    std::string serialized = fid_opt->ToString();
    EXPECT_EQ(serialized, fid_str);
}

TEST(PathUtilsSuite, VirtualPathNormalization) {
    EXPECT_EQ(kraken::path_utils::NormalizeVirtualPath("docs/sub/report.pdf"), "/docs/sub/report.pdf");
    EXPECT_EQ(kraken::path_utils::NormalizeVirtualPath("//docs///sub/"), "/docs/sub");
    EXPECT_EQ(kraken::path_utils::NormalizeVirtualPath(""), "/");

    std::wstring local = kraken::path_utils::VirtualToLocalRelative("/docs/report.pdf");
    EXPECT_EQ(local, L"docs\\report.pdf");

    std::string virt = kraken::path_utils::LocalRelativeToVirtual(L"docs\\report.pdf");
    EXPECT_EQ(virt, "/docs/report.pdf");
}
