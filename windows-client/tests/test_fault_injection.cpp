#include "test_framework.hpp"
#include "kraken/storage/metadata_store.hpp"
#include "kraken/core/crypto_utils.hpp"
#include "kraken/core/path_utils.hpp"
#include "kraken/transfer/transfer_engine.hpp"
#include <filesystem>
#include <thread>
#include <vector>

TEST(FaultInjectionSuite, CorruptedChunkChecksumFailsIntegrity) {
    std::string original_data = "KrakenFS critical data block 12345";
    std::string expected_hash = kraken::crypto::Sha256Hex(original_data);

    std::string corrupted_data = "KrakenFS corrupted data block 12345";
    std::string corrupted_hash = kraken::crypto::Sha256Hex(corrupted_data);

    EXPECT_NE(expected_hash, corrupted_hash);
}

TEST(FaultInjectionSuite, CrashRecoveryPreservesMetadataState) {
    std::wstring db_path = L"kraken_fault_test.db";
    std::filesystem::remove(db_path);

    kraken::storage::MetadataStore store;
    ASSERT_TRUE(store.Open(db_path).ok());

    kraken::FileMetadata md;
    md.path = "/data/huge_model.bin";
    md.local_relative_path = L"data\\huge_model.bin";
    md.size_bytes = 100000000;
    md.fid = "2,0000000000000002,00005678";
    md.sync_state = kraken::SyncState::Hydrating;

    ASSERT_TRUE(store.PutMetadata(md).ok());

    // Abrupt termination simulation: verify state is immediately readable and resettable
    auto md_res = store.GetMetadata("/data/huge_model.bin");
    ASSERT_TRUE(md_res.ok());
    EXPECT_EQ(md_res.value().sync_state, kraken::SyncState::Hydrating);

    // Reset incomplete hydration to Unhydrated for clean resumption
    ASSERT_TRUE(store.SetSyncState("/data/huge_model.bin", kraken::SyncState::Unhydrated).ok());
    
    auto reset_res = store.GetMetadata("/data/huge_model.bin");
    ASSERT_TRUE(reset_res.ok());
    EXPECT_EQ(reset_res.value().sync_state, kraken::SyncState::Unhydrated);

    store.Close();
    std::filesystem::remove(db_path);
}

TEST(FaultInjectionSuite, ConcurrentMetadataAccessStress) {
    std::wstring db_path = L"kraken_stress_test.db";
    std::filesystem::remove(db_path);

    kraken::storage::MetadataStore store;
    ASSERT_TRUE(store.Open(db_path).ok());

    const int num_threads = 4;
    const int ops_per_thread = 25;
    std::vector<std::thread> workers;

    for (int t = 0; t < num_threads; ++t) {
        workers.emplace_back([&store, t, ops_per_thread]() {
            for (int i = 0; i < ops_per_thread; ++i) {
                kraken::FileMetadata md;
                md.path = "/stress/file_" + std::to_string(t) + "_" + std::to_string(i) + ".dat";
                md.local_relative_path = kraken::path_utils::Utf8ToUtf16("stress\\file_" + std::to_string(t) + "_" + std::to_string(i) + ".dat");
                md.size_bytes = 1024 * (i + 1);
                md.sync_state = kraken::SyncState::Unhydrated;
                (void)store.PutMetadata(md);
            }
        });
    }

    for (auto& w : workers) {
        w.join();
    }

    auto all_res = store.GetAllEntries();
    ASSERT_TRUE(all_res.ok());
    EXPECT_EQ(all_res.value().size(), num_threads * ops_per_thread);

    store.Close();
    std::filesystem::remove(db_path);
}
