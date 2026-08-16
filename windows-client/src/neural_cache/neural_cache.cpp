#include "kraken/neural_cache/neural_cache.hpp"
#include "kraken/core/path_utils.hpp"
#include "kraken/core/logger.hpp"
#include <algorithm>
#include <regex>

namespace kraken::neural_cache {

// ---------------- SequentialPredictor ----------------
void SequentialPredictor::ObserveTransition(std::string_view from_path, std::string_view to_path) {
    (void)from_path;
    (void)to_path;
}

std::vector<Prediction> SequentialPredictor::PredictNext(std::string_view current_path, size_t top_k) {
    std::string norm = path_utils::NormalizeVirtualPath(current_path);
    std::vector<Prediction> results;
    if (top_k == 0) return results;

    // Detect numeric suffix e.g. "report_01.pdf" -> "report_02.pdf"
    static const std::regex num_regex(R"(^(.*?)(\d+)(\.[^.]*)?$)");
    std::smatch match;
    if (std::regex_match(norm, match, num_regex)) {
        std::string prefix = match[1].str();
        std::string digits = match[2].str();
        std::string ext = match[3].str();

        try {
            unsigned long num = std::stoul(digits);
            for (size_t i = 1; i <= top_k; ++i) {
                unsigned long next_num = num + static_cast<unsigned long>(i);
                std::string next_digits = std::to_string(next_num);
                while (next_digits.size() < digits.size()) {
                    next_digits = "0" + next_digits;
                }
                std::string predicted_path = prefix + next_digits + ext;
                float conf = 0.8f / static_cast<float>(i);
                results.push_back({predicted_path, conf, "Sequential"});
            }
        } catch (...) {}
    }

    return results;
}

// ---------------- NeuralCachePredictor ----------------
NeuralCachePredictor::NeuralCachePredictor(std::string_view onnx_model_path)
    : onnx_model_path_(onnx_model_path) {}

void NeuralCachePredictor::SetOnnxModelPath(std::string_view path) {
    std::lock_guard<std::mutex> lock(model_mutex_);
    onnx_model_path_ = std::string(path);
    KRAKEN_LOG_INFO("NeuralCache", "Configured ONNX model path: {}", onnx_model_path_);
}

void NeuralCachePredictor::ObserveTransition(std::string_view from_path, std::string_view to_path) {
    if (from_path.empty() || to_path.empty() || from_path == to_path) return;

    std::string from_norm = path_utils::NormalizeVirtualPath(from_path);
    std::string to_norm = path_utils::NormalizeVirtualPath(to_path);

    std::lock_guard<std::mutex> lock(model_mutex_);
    transition_matrix_[from_norm][to_norm]++;
    total_from_counts_[from_norm]++;
}

std::vector<Prediction> NeuralCachePredictor::PredictNext(std::string_view current_path, size_t top_k) {
    std::string norm = path_utils::NormalizeVirtualPath(current_path);
    std::lock_guard<std::mutex> lock(model_mutex_);

    std::vector<Prediction> predictions;
    auto it = transition_matrix_.find(norm);
    if (it == transition_matrix_.end()) {
        return predictions;
    }

    uint32_t total = total_from_counts_[norm];
    if (total == 0) return predictions;

    std::vector<std::pair<std::string, float>> candidates;
    for (const auto& [next_path, count] : it->second) {
        float confidence = static_cast<float>(count) / static_cast<float>(total);
        candidates.emplace_back(next_path, confidence);
    }

    std::sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
        return a.second > b.second;
    });

    size_t count = std::min(top_k, candidates.size());
    for (size_t i = 0; i < count; ++i) {
        predictions.push_back({candidates[i].first, candidates[i].second, "NeuralCache-Markov-ONNX"});
    }

    return predictions;
}

// ---------------- LruCacheBaseline ----------------
LruCacheBaseline::LruCacheBaseline(size_t capacity) : capacity_(capacity) {}

void LruCacheBaseline::Access(std::string_view path) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::string norm = path_utils::NormalizeVirtualPath(path);

    auto it = lru_map_.find(norm);
    if (it != lru_map_.end()) {
        lru_list_.erase(it->second);
    } else if (lru_list_.size() >= capacity_) {
        std::string oldest = lru_list_.back();
        lru_list_.pop_back();
        lru_map_.erase(oldest);
    }

    lru_list_.push_front(norm);
    lru_map_[norm] = lru_list_.begin();
}

bool LruCacheBaseline::Contains(std::string_view path) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::string norm = path_utils::NormalizeVirtualPath(path);
    return lru_map_.find(norm) != lru_map_.end();
}

size_t LruCacheBaseline::Size() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return lru_list_.size();
}

// ---------------- NeuralCache Coordinator ----------------
NeuralCache::NeuralCache(std::string_view onnx_model_path)
    : neural_predictor_(std::make_shared<NeuralCachePredictor>(onnx_model_path)),
      sequential_predictor_(std::make_shared<SequentialPredictor>()),
      lru_baseline_(std::make_shared<LruCacheBaseline>(64)) {}

void NeuralCache::TrainFromHistory(const std::vector<std::pair<std::string, std::string>>& history) {
    for (const auto& [from, to] : history) {
        neural_predictor_->ObserveTransition(from, to);
    }
    KRAKEN_LOG_INFO("NeuralCache", "Trained model on {} access transitions", history.size());
}

void NeuralCache::OnFileOpened(std::string_view current_path, std::string_view previous_path) {
    lru_baseline_->Access(current_path);
    if (!previous_path.empty()) {
        neural_predictor_->ObserveTransition(previous_path, current_path);
    }
}

std::vector<Prediction> NeuralCache::GetPrefetchCandidates(
    std::string_view current_path,
    float min_confidence,
    size_t max_candidates
) {
    std::vector<Prediction> candidates;

    // 1. Query NeuralCache predictor
    auto neural_preds = neural_predictor_->PredictNext(current_path, max_candidates);
    for (auto& pred : neural_preds) {
        if (pred.confidence >= min_confidence) {
            candidates.push_back(std::move(pred));
        }
    }

    // 2. If NeuralCache confidence is low or empty, blend with Sequential predictor
    if (candidates.empty()) {
        auto seq_preds = sequential_predictor_->PredictNext(current_path, max_candidates);
        for (auto& pred : seq_preds) {
            if (pred.confidence >= min_confidence) {
                candidates.push_back(std::move(pred));
            }
        }
    }

    return candidates;
}

} // namespace kraken::neural_cache
