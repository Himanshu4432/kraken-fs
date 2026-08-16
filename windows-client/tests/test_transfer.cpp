#include "test_framework.hpp"
#include "kraken/transfer/transfer_engine.hpp"

TEST(TransferSuite, ExponentialBackoffCalculation) {
    kraken::ClientConfig config;
    config.initial_retry_backoff_ms = 100;
    config.max_retry_backoff_ms = 2000;

    kraken::transfer::TransferEngine engine(config);

    EXPECT_EQ(engine.CalculateBackoffMs(0), 0);

    for (uint32_t attempt = 1; attempt <= 5; ++attempt) {
        uint32_t bo = engine.CalculateBackoffMs(attempt);
        EXPECT_GE(bo, config.initial_retry_backoff_ms / 2);
        EXPECT_LE(bo, config.max_retry_backoff_ms);
    }
}

TEST(TransferSuite, CancellationFlagStopsTransfer) {
    kraken::ClientConfig config;
    kraken::transfer::TransferEngine engine(config);

    std::atomic<bool> cancel_token{true};
    kraken::ByteBuffer buf("dummy data payload");
    auto up_res = engine.UploadFile("http://localhost:9999", "/test.dat", buf, &cancel_token);
    EXPECT_FALSE(up_res.ok());
    EXPECT_EQ(up_res.error(), kraken::KrakenError::TransferCancelled);
}
