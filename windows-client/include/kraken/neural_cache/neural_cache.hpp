#pragma once

#include "kraken/core/result.hpp"
#include <string>
#include <string_view>
#include <vector>
#include <unordered_map>
#include <memory>
#include <mutex>
#include <list>

namespace kraken::neural_cache {

struct Prediction {
    std::string target_path;
    float confidence{0.0f};
    std::string model_name;
};

// Interface for next-file access prediction algorithms
class INextFilePredictor {
public:
    virtual ~INextFilePredictor() = default;
    virtual void ObserveTransition(std::string_view from_path, std::string_view to_path) = 0;
    [[nodiscard]] virtual std::vector<Prediction> PredictNext(std::string_view current_path, size_t top_k = 3) = 0;
    [[nodiscard]] virtual std::string_view Name() const noexcept = 0;
};

// Sequential / Lexicographical next-file heuristic predictor
class SequentialPredictor : public INextFilePredictor {
public:
    void ObserveTransition(std::string_view from_path, std::string_view to_path) override;
    [[nodiscard]] std::vector<Prediction> PredictNext(std::string_view current_path, size_t top_k = 3) override;
    [[nodiscard]] std::string_view Name() const noexcept override { return "Sequential"; }
};

// NeuralCache predictor (with ONNX Runtime variable hook & Markov transition inference)
class NeuralCachePredictor : public INextFilePredictor {
public:
    explicit NeuralCachePredictor(std::string_view onnx_model_path = "");
    ~NeuralCachePredictor() override = default;

    void SetOnnxModelPath(std::string_view path);
    [[nodiscard]] const std::string& GetOnnxModelPath() const noexcept { return onnx_model_path_; }

    void ObserveTransition(std::string_view from_path, std::string_view to_path) override;
    [[nodiscard]] std::vector<Prediction> PredictNext(std::string_view current_path, size_t top_k = 3) override;
    [[nodiscard]] std::string_view Name() const noexcept override { return "NeuralCache-ONNX"; }

private:
    std::string onnx_model_path_; // ONNX model variable / placeholder
    std::mutex model_mutex_;
    // Transition counts: from_path -> (to_path -> count)
    std::unordered_map<std::string, std::unordered_map<std::string, uint32_t>> transition_matrix_;
    std::unordered_map<std::string, uint32_t> total_from_counts_;
};

// LRU Cache baseline model for comparison
class LruCacheBaseline {
public:
    explicit LruCacheBaseline(size_t capacity);
    void Access(std::string_view path);
    [[nodiscard]] bool Contains(std::string_view path) const;
    [[nodiscard]] size_t Size() const;

private:
    size_t capacity_;
    mutable std::mutex mutex_;
    std::list<std::string> lru_list_;
    std::unordered_map<std::string, std::list<std::string>::iterator> lru_map_;
};

// Master NeuralCache coordinator comparing Neural vs Sequential vs LRU
class NeuralCache {
public:
    explicit NeuralCache(std::string_view onnx_model_path = "");
    ~NeuralCache() = default;

    void TrainFromHistory(const std::vector<std::pair<std::string, std::string>>& history);
    void OnFileOpened(std::string_view current_path, std::string_view previous_path = "");

    [[nodiscard]] std::vector<Prediction> GetPrefetchCandidates(
        std::string_view current_path,
        float min_confidence = 0.65f,
        size_t max_candidates = 3
    );

    [[nodiscard]] std::shared_ptr<NeuralCachePredictor> GetNeuralPredictor() const { return neural_predictor_; }
    [[nodiscard]] std::shared_ptr<SequentialPredictor> GetSequentialPredictor() const { return sequential_predictor_; }
    [[nodiscard]] std::shared_ptr<LruCacheBaseline> GetLruBaseline() const { return lru_baseline_; }

private:
    std::shared_ptr<NeuralCachePredictor> neural_predictor_;
    std::shared_ptr<SequentialPredictor> sequential_predictor_;
    std::shared_ptr<LruCacheBaseline> lru_baseline_;
};

} // namespace kraken::neural_cache
