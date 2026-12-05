#include "voices.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "audio.hpp"

#ifdef SIDECAR_HAS_ONNX
#include <onnxruntime_cxx_api.h>
#endif

namespace sidecar {
namespace fs = std::filesystem;

const std::vector<Voice>& kokoroVoices() {
    static const std::vector<Voice> v = {
        {"heart", "Heart", 3, false},   {"bella", "Bella", 2, false},   {"nicole", "Nicole", 6, false},
        {"sarah", "Sarah", 9, false},   {"sky", "Sky", 10, false},      {"nova", "Nova", 7, false},
        {"michael", "Michael", 16, false}, {"adam", "Adam", 11, false}, {"puck", "Puck", 18, false},
        {"eric", "Eric", 13, false},    {"liam", "Liam", 15, false},    {"onyx", "Onyx", 17, false},
        {"emma", "Emma", 21, true},     {"lily", "Lily", 23, true},     {"alice", "Alice", 20, true},
        {"george", "George", 26, true}, {"lewis", "Lewis", 27, true},   {"daniel", "Daniel", 24, true},
    };
    return v;
}

#ifdef SIDECAR_HAS_ONNX
struct VoiceEngine::Model {
    Ort::Env env{ORT_LOGGING_LEVEL_WARNING, "finstack-sidecar"};
    std::unique_ptr<Ort::Session> session;
};
#else
struct VoiceEngine::Model {};
#endif

VoiceEngine::VoiceEngine(std::string modelDir, int threads) : dir_(std::move(modelDir)), threads_(threads) {}
VoiceEngine::~VoiceEngine() = default;

namespace {
std::string modelFile(const std::string& dir) {
    for (const char* name : {"model.int8.onnx", "model.onnx"})
        if (fs::exists(fs::path(dir) / name)) return (fs::path(dir) / name).string();
    return {};
}
} // namespace

bool VoiceEngine::available() const {
#ifdef SIDECAR_HAS_ONNX
    return !modelFile(dir_).empty() && fs::exists(fs::path(dir_) / "voices.bin") && fs::exists(fs::path(dir_) / "tokens.txt");
#else
    return false;
#endif
}

std::string VoiceEngine::problem() const {
#ifndef SIDECAR_HAS_ONNX
    return "this Sidecar was built without ONNX Runtime";
#else
    if (!available()) return "the voice model isn't installed in " + dir_;
    return problem_;
#endif
}

bool VoiceEngine::loaded() const { return model_ != nullptr; }

bool VoiceEngine::warm() {
    std::lock_guard<std::mutex> g(m_);
    return loadLocked();
}

void VoiceEngine::unloadIfIdle(std::chrono::seconds idleFor) {
    std::lock_guard<std::mutex> g(m_);
    if (model_ && std::chrono::steady_clock::now() - lastUse_ > idleFor) model_.reset();
}

bool VoiceEngine::loadLocked() {
    lastUse_ = std::chrono::steady_clock::now();
    if (model_) return true;
#ifndef SIDECAR_HAS_ONNX
    problem_ = "this Sidecar was built without ONNX Runtime";
    return false;
#else
    if (!available()) {
        problem_ = "the voice model isn't installed in " + dir_;
        return false;
    }
    try {
        if (tokens_.empty()) {
            std::ifstream in(fs::path(dir_) / "tokens.txt");
            std::string line;
            while (std::getline(in, line)) {
                // "<sound> <number>"; the sound can be a space itself.
                const auto sp = line.rfind(' ');
                if (sp == std::string::npos) continue;
                std::string sym = line.substr(0, sp);
                if (sym.empty()) sym = " ";
                tokens_[sym] = std::stoll(line.substr(sp + 1));
            }
            std::ifstream vb(fs::path(dir_) / "voices.bin", std::ios::binary | std::ios::ate);
            const auto bytes = static_cast<size_t>(vb.tellg());
            vb.seekg(0);
            styles_.resize(bytes / sizeof(float));
            vb.read(reinterpret_cast<char*>(styles_.data()), static_cast<std::streamsize>(styles_.size() * sizeof(float)));
            us_.load((fs::path(dir_) / "lexicon-us-en.txt").string());
            gb_.load((fs::path(dir_) / "lexicon-gb-en.txt").string());
        }
        auto m = std::make_unique<Model>();
        Ort::SessionOptions so;
        so.SetIntraOpNumThreads(threads_);
        so.SetInterOpNumThreads(1);
        so.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
        m->session = std::make_unique<Ort::Session>(m->env, modelFile(dir_).c_str(), so);
        model_ = std::move(m);
        problem_.clear();
        return true;
    } catch (const std::exception& e) {
        problem_ = std::string("the voice model couldn't load: ") + e.what();
        return false;
    }
#endif
}

std::vector<float> VoiceEngine::say(const std::string& text, const std::string& voiceId, float speed, double lufs) {
    std::lock_guard<std::mutex> g(m_);
    if (!loadLocked()) return {};
#ifndef SIDECAR_HAS_ONNX
    return {};
#else
    const auto& all = kokoroVoices();
    const auto voice = std::find_if(all.begin(), all.end(), [&](const Voice& v) { return v.id == voiceId; });
    const Voice& v = voice == all.end() ? all.front() : *voice;
    const Phonemizer& ph = v.british && gb_.loaded() ? gb_ : us_;
    constexpr int kStyle = 256, kRows = 510;
    std::vector<std::vector<float>> parts;
    Ort::MemoryInfo mem = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    try {
        for (const auto& sentence : ph.sentences(text)) {
            // The sounds as the model's numbers, padded with 0 at both ends; long sentences in pieces of 500.
            std::vector<int64_t> ids;
            for (const auto& s : sentence)
                if (auto it = tokens_.find(s); it != tokens_.end()) ids.push_back(it->second);
            for (size_t at = 0; at < ids.size(); at += 500) {
                std::vector<int64_t> input{0};
                input.insert(input.end(), ids.begin() + static_cast<std::ptrdiff_t>(at),
                             ids.begin() + static_cast<std::ptrdiff_t>(std::min(ids.size(), at + 500)));
                input.push_back(0);
                // The voice's style for a sentence this long.
                const size_t row = std::min<size_t>(input.size() - 2, kRows - 1);
                const size_t base = (static_cast<size_t>(v.index) * kRows + row) * kStyle;
                if (base + kStyle > styles_.size()) break;
                std::vector<float> style(styles_.begin() + static_cast<std::ptrdiff_t>(base),
                                         styles_.begin() + static_cast<std::ptrdiff_t>(base + kStyle));
                float spd = speed;
                const int64_t tokShape[2] = {1, static_cast<int64_t>(input.size())};
                const int64_t styleShape[2] = {1, kStyle};
                const int64_t speedShape[1] = {1};
                std::vector<Ort::Value> inputs;
                inputs.push_back(Ort::Value::CreateTensor<int64_t>(mem, input.data(), input.size(), tokShape, 2));
                inputs.push_back(Ort::Value::CreateTensor<float>(mem, style.data(), style.size(), styleShape, 2));
                inputs.push_back(Ort::Value::CreateTensor<float>(mem, &spd, 1, speedShape, 1));
                const char* inNames[] = {"tokens", "style", "speed"};
                const char* outNames[] = {"audio"};
                auto out = model_->session->Run(Ort::RunOptions{nullptr}, inNames, inputs.data(), 3, outNames, 1);
                const float* audio = out[0].GetTensorData<float>();
                const size_t n = out[0].GetTensorTypeAndShapeInfo().GetElementCount();
                parts.emplace_back(audio, audio + n);
            }
        }
    } catch (const std::exception& e) {
        problem_ = std::string("the voice model failed: ") + e.what();
        return {};
    }
    auto joined = audio::join(parts, kRate);
    audio::normalize(joined, kRate, lufs);
    lastUse_ = std::chrono::steady_clock::now();
    return joined;
#endif
}

} // namespace sidecar
