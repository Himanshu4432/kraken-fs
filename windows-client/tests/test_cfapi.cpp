#include "test_framework.hpp"
#include "kraken/cfapi/cf_sync_root.hpp"
#include "kraken/cfapi/placeholder_manager.hpp"
#include <filesystem>

TEST(CfApiSuite, SyncRootLifecycle) {
    std::wstring test_root = L"./test_cf_root";
    std::filesystem::remove_all(test_root);

    kraken::cfapi::CfSyncRoot sync_root(test_root);
    auto reg_res = sync_root.RegisterProvider(L"TestKrakenProvider", L"1.0.0");
    EXPECT_TRUE(reg_res.ok());

    auto unreg_res = sync_root.UnregisterProvider();
    EXPECT_TRUE(unreg_res.ok());

    std::filesystem::remove_all(test_root);
}

TEST(CfApiSuite, PlaceholderCreationAndStatus) {
    std::wstring test_root = L"./test_cf_placeholders";
    std::filesystem::remove_all(test_root);
    std::filesystem::create_directories(test_root);

    kraken::cfapi::PlaceholderManager mgr(test_root);

    kraken::FileMetadata md;
    md.path = "/test_file.txt";
    md.local_relative_path = L"test_file.txt";
    md.type = kraken::EntryType::File;
    md.size_bytes = 4096;
    md.sync_state = kraken::SyncState::Unhydrated;

    auto create_res = mgr.CreatePlaceholder(md);
    EXPECT_TRUE(create_res.ok());

    EXPECT_TRUE(mgr.IsPlaceholder("/test_file.txt"));

    std::filesystem::remove_all(test_root);
}
