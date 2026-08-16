#include "test_framework.hpp"
#include "kraken/neural_cache/neural_cache.hpp"
#include "kraken/neural_cache/sequence_recorder.hpp"

TEST(NeuralCacheSuite, SequentialPrediction) {
    kraken::neural_cache::SequentialPredictor predictor;
    auto preds = predictor.PredictNext("/dataset/img_001.png", 2);
    ASSERT_EQ(preds.size(), 2);
    EXPECT_EQ(preds[0].target_path, "/dataset/img_002.png");
    EXPECT_EQ(preds[1].target_path, "/dataset/img_003.png");
}

TEST(NeuralCacheSuite, MarkovNeuralTransitionPrediction) {
    kraken::neural_cache::NeuralCache neural_cache;

    // Train on a known transition: report.pdf -> appendix.pdf (8 times) vs report.pdf -> notes.txt (2 times)
    for (int i = 0; i < 8; ++i) {
        neural_cache.OnFileOpened("/docs/appendix.pdf", "/docs/report.pdf");
    }
    for (int i = 0; i < 2; ++i) {
        neural_cache.OnFileOpened("/docs/notes.txt", "/docs/report.pdf");
    }

    auto candidates = neural_cache.GetPrefetchCandidates("/docs/report.pdf", 0.5f, 3);
    ASSERT_FALSE(candidates.empty());
    EXPECT_EQ(candidates[0].target_path, "/docs/appendix.pdf");
    EXPECT_GE(candidates[0].confidence, 0.75f);
}

TEST(NeuralCacheSuite, LruCacheBaselineBehavior) {
    kraken::neural_cache::LruCacheBaseline lru(2);
    lru.Access("/a.txt");
    lru.Access("/b.txt");
    EXPECT_TRUE(lru.Contains("/a.txt"));
    EXPECT_TRUE(lru.Contains("/b.txt"));

    lru.Access("/c.txt"); // Evicts /a.txt
    EXPECT_FALSE(lru.Contains("/a.txt"));
    EXPECT_TRUE(lru.Contains("/b.txt"));
    EXPECT_TRUE(lru.Contains("/c.txt"));
}
