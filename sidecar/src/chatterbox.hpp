// The DJ's natural voices: Chatterbox Turbo on the graphics card, each voice cloned from a narrator's clip
// (docs/sidecar.md). The model runs in a small worker (sidecar/chatterbox/worker.py, with the PyTorch environment the
// old companion left) that this class starts when a voice is needed and stops after quiet minutes, so nothing of it
// stays in the PC's memory or the card's while nobody listens. Kokoro stays the fallback.
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <sys/types.h>

namespace sidecar {

struct ChatterboxConfig {
    std::string python;   // the environment's python (with torch and the chatterbox package)
    std::string worker;   // worker.py
    std::string model;    // Chatterbox Turbo's folder (t3_turbo_v1.safetensors, s3gen_meanflow.safetensors, ...)
    std::string voices;   // one clip per voice: Emma.wav is the voice "emma"
    std::string dataDir;  // the conditionals made from the clips and the card's kernel cache go under here
    std::map<std::string, std::string> env;  // added to the worker's environment (HSA_OVERRIDE_GFX_VERSION=10.3.0...)
    int port = 8099;
    int threads = 4;
};

struct ChatterboxVoice {
    std::string id, name;
    long long v = 0;  // changes when the voice's clip does
};

// How a line is said: Turbo's own settings, plus the pace (the spoken features stretched before the vocoder).
struct Delivery {
    std::string tag;         // a style tag put before the text ([happy], [sarcastic], [sigh]...), "" for none
    float temperature = 0.8f;
    float topP = 0.95f;
    float repetition = 1.2f;
    float pace = 1.0f;
};

class Chatterbox {
public:
    explicit Chatterbox(ChatterboxConfig cfg);
    ~Chatterbox();

    // The files are there (the environment, the worker, the model, at least one clip).
    bool configured() const;
    bool loaded() const { return state_ == State::Ready; }
    bool loading() const { return state_ == State::Starting; }
    std::string problem() const;
    // Every voice: the model's own ("default", named Chatterbox) and one per clip, read from the folder (the worker
    // doesn't need to be running).
    std::vector<ChatterboxVoice> voices() const;
    bool hasVoice(const std::string& id) const;

    // Starts the worker and loads the model in the background; returns at once. Counts as use (the model stays).
    void warm();
    // The text in the voice, 24 kHz mono, not yet levelled. Waits up to `wait` for the model to load. Empty when it
    // can't (problem() says why). background: yields to every line that isn't (the pre-made previews).
    std::vector<float> say(const std::string& text, const std::string& voiceId, const Delivery& d,
                           std::chrono::seconds wait, bool background = false);
    // Stops the worker after idleFor without a line or a warm-up.
    void stopIfIdle(std::chrono::seconds idleFor);
    void stop();
    // Stops it for good (the Sidecar is closing): nothing starts it again.
    void close();

    static constexpr int kRate = 24000;

private:
    enum class State { Stopped, Starting, Ready, Failed };
    void loadThread(uint64_t gen);
    bool spawnLocked();
    void killLocked();
    bool aliveLocked();
    std::vector<float> sayPiece(const std::string& text, const std::string& voiceId, const Delivery& d, uint64_t seed);

    ChatterboxConfig cfg_;
    mutable std::mutex m_;           // state_, pid_, problem_
    std::condition_variable changed_;
    std::atomic<State> state_{State::Stopped};
    pid_t pid_ = 0;
    std::string problem_;
    std::chrono::steady_clock::time_point lastUse_{}, failedAt_{};
    std::thread loader_;             // starts the worker and loads the model
    uint64_t gen_ = 0;               // a load or a stop since: an older loader leaves the state alone
    std::mutex talk_;                // one request to the worker at a time
    std::atomic<int> waiting_{0};    // lines (not previews) waiting for the worker
    std::atomic<bool> closed_{false};
};

} // namespace sidecar
