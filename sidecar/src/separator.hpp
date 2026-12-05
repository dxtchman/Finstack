// Sing mode's vocals: Mel-Band RoFormer (Kimberley Jensen's vocals model) on the CPU through ONNX Runtime. The
// Sidecar does the STFT and its inverse; the model maps the song's spectrum to the vocals' (roformer/vocals.onnx).
#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace sidecar {

class Separator {
public:
    Separator(std::string modelDir, int threads);
    ~Separator();
    bool available() const;
    std::string problem() const { return problem_; }

    // One chunk (interleaved stereo, 352800 frames at 44.1 kHz) to its vocals (same length); empty on failure.
    std::vector<float> chunk(const std::vector<float>& stereo);
    // A whole song (interleaved stereo, 44.1 kHz) to its vocals, in chunks overlapping by 1/8 and crossfaded, as the
    // companion did. progress(0..1) as it goes; empty on failure.
    std::vector<float> vocals(const std::vector<float>& stereo, const std::function<void(double)>& progress);
    void unloadIfIdle(std::chrono::seconds idle);
    bool warm() {
        std::lock_guard<std::mutex> g(m_);
        return loadLocked();
    }

    static constexpr int kRate = 44100;
    static constexpr size_t kChunk = 352800, kFft = 2048, kHop = 441;

private:
    struct Model;
    bool loadLocked();
    std::string dir_;
    int threads_;
    std::mutex m_;
    std::unique_ptr<Model> model_;
    std::chrono::steady_clock::time_point used_{};
    std::string problem_;
};

} // namespace sidecar
