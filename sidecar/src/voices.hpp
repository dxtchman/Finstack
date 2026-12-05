// The DJ's voices: Kokoro-82M through ONNX Runtime on the CPU (docs/sidecar.md). The model's files live in one
// folder: model.int8.onnx (or model.onnx), voices.bin (every voice's style table), tokens.txt (sound → number) and
// the US and UK pronunciation dictionaries (lexicon-us-en.txt, lexicon-gb-en.txt).
#pragma once

#include <chrono>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "phonemes.hpp"

namespace sidecar {

struct Voice {
    std::string id, name;
    int index = 0;      // its row in voices.bin
    bool british = false;
};

// The English voices Kokoro v1.0 has, by their row in voices.bin.
const std::vector<Voice>& kokoroVoices();

class VoiceEngine {
public:
    explicit VoiceEngine(std::string modelDir, int threads);
    ~VoiceEngine();

    // True when the model's files are there (and this build has ONNX Runtime).
    bool available() const;
    std::string problem() const;
    bool loaded() const;
    // Loads the model now (the DJ is starting), so the first line doesn't wait.
    bool warm();
    // Unloads it after idleFor without a line.
    void unloadIfIdle(std::chrono::seconds idleFor);

    // The line in the voice, 24 kHz mono, evenly loud; empty with problem() set when it can't.
    std::vector<float> say(const std::string& text, const std::string& voiceId, float speed = 1.0f, double lufs = -16.0);
    static constexpr int kRate = 24000;

private:
    struct Model;
    bool loadLocked();
    std::string dir_;
    int threads_;
    std::mutex m_;
    std::unique_ptr<Model> model_;
    Phonemizer us_, gb_;
    std::unordered_map<std::string, int64_t> tokens_;
    std::vector<float> styles_;  // voices × 510 × 256
    std::string problem_;
    std::chrono::steady_clock::time_point lastUse_{};
};

} // namespace sidecar
