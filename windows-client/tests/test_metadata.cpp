#include "test_framework.hpp"
#include "kraken/storage/metadata_store.hpp"
#include "kraken/core/path_utils.hpp"
#include <filesystem>

TEST(MetadataSuite, WalDatabaseLifecycleAndCrud) {
    std::wstring db_path = L"kraken_test_metadata.db";
    std::filesystem::remove(db_path);

    kraken::storage::MetadataStore store;
    ASSERT_TRUE(store.Open(db_path).ok());
    EXPECT_TRUE(store.IsOpen());

    kraken::FileMetadata md;
    md.path = "/docs/spec.pdf";
    md.local_relative_path = L"docs\\spec.pdf";
    md.type = kraken::EntryType::File;
    md.size_bytes = 1048576;
    md.fid = "1,0000000000000001,0000abcd";
    md.sha256_hash = "aabbccddeeff00112233445566778899aabbccddeeff00112233445566778899";
    md.sync_state = kraken::SyncState::Unhydrated;

    ASSERT_TRUE(store.PutMetadata(md).ok());

    auto get_res = store.GetMetadata("/docs/spec.pdf");
    ASSERT_TRUE(get_res.ok());
    EXPECT_EQ(get_res.value().size_bytes, 1048576);
    EXPECT_EQ(get_res.value().fid, md.fid);
    EXPECT_EQ(get_res.value().sync_state, kraken::SyncState::Unhydrated);

    // Atomic State Transitions
    ASSERT_TRUE(store.TransitionState("/docs/spec.pdf", kraken::SyncState::Unhydrated, kraken::SyncState::Hydrating).ok());
    ASSERT_TRUE(store.TransitionState("/docs/spec.pdf", kraken::SyncState::Hydrating, kraken::SyncState::Hydrated).ok());
    
    // Invalid transition should fail
    auto invalid_res = store.TransitionState("/docs/spec.pdf", kraken::SyncState::Unhydrated, kraken::SyncState::Dirty);
    EXPECT_FALSE(invalid_res.ok());

    store.Close();
    std::filesystem::remove(db_path);
}

TEST(MetadataSuite, AccessSequenceLogging) {
    std::wstring db_path = L"kraken_test_seq.db";
    std::filesystem::remove(db_path);

    kraken::storage::MetadataStore store;
    ASSERT_TRUE(store.Open(db_path).ok());

    (void)store.LogFileAccess("/docs/report.pdf", "/docs/intro.pdf", "explorer.exe", 0);
    (void)store.LogFileAccess("/docs/appendix.pdf", "/docs/report.pdf", "explorer.exe", 0);

    auto seq_res = store.GetRecentAccessSequences(10);
    ASSERT_TRUE(seq_res.ok());
    EXPECT_EQ(seq_res.value().size(), 2);

    store.Close();
    std::filesystem::remove(db_path);
}
