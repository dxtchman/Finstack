// CLAP2 (laion/clap2-large-audioxl-s1B) through ONNX Runtime: sentences and 20-second song clips to points in the
// same 960-number space. Each half loads when first used and goes after a while without use.
#pragma once

#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "tokenizer.hpp"

namespace sidecar {

class Clap {
public:
    Clap(std::string modelDir, int threads);
    ~Clap();
    bool available() const;  // the model files are there (and this build has ONNX Runtime)
    std::string problem() const { return problem_; }

    // Unit vectors (960) for each sentence; empty when the model couldn't run.
    std::vector<std::vector<float>> text(const std::vector<std::string>& sentences);
    // The unit vector for 20 s of 32 kHz mono audio (shorter is looped to 20 s); empty when it couldn't run.
    std::vector<float> audio(std::vector<float> wave);
    void unloadIfIdle(std::chrono::seconds idle);

    static constexpr int kRate = 32000;
    static constexpr int kClipSeconds = 20;

private:
    struct Model;
    std::string dir_;
    int threads_;
    std::mutex m_;
    std::unique_ptr<Model> text_, audio_;
    BpeTokenizer tok_;
    std::chrono::steady_clock::time_point textUsed_{}, audioUsed_{};
    std::string problem_;
};

} // namespace sidecar
