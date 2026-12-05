#include "clap.hpp"

#include <cmath>
#include <filesystem>

#include "dsp.hpp"
#include "onnx.hpp"

namespace sidecar {
namespace fs = std::filesystem;

#ifdef SIDECAR_HAS_ONNX
struct Clap::Model {
    std::unique_ptr<Ort::Session> session;
};
#else
struct Clap::Model {};
#endif

Clap::Clap(std::string modelDir, int threads) : dir_(std::move(modelDir)), threads_(threads) {}
Clap::~Clap() = default;

bool Clap::available() const {
#ifdef SIDECAR_HAS_ONNX
    return fs::exists(fs::path(dir_) / "text.onnx") && fs::exists(fs::path(dir_) / "r50k_base.tiktoken");
#else
    return false;
#endif
}

void Clap::unloadIfIdle(std::chrono::seconds idle) {
    std::lock_guard<std::mutex> g(m_);
    const auto now = std::chrono::steady_clock::now();
    if (text_ && now - textUsed_ > idle) text_.reset();
    if (audio_ && now - audioUsed_ > idle) audio_.reset();
}

namespace {
void normalize(float* v, size_t n) {
    double s = 0;
    for (size_t i = 0; i < n; i++) s += static_cast<double>(v[i]) * v[i];
    const float k = static_cast<float>(1.0 / (std::sqrt(s) + 1e-9));
    for (size_t i = 0; i < n; i++) v[i] *= k;
}
} // namespace

std::vector<std::vector<float>> Clap::text(const std::vector<std::string>& sentences) {
#ifndef SIDECAR_HAS_ONNX
    problem_ = "this Sidecar was built without ONNX Runtime";
    return {};
#else
    std::lock_guard<std::mutex> g(m_);
    textUsed_ = std::chrono::steady_clock::now();
    try {
        if (!tok_.loaded() && !tok_.load((fs::path(dir_) / "r50k_base.tiktoken").string())) {
            problem_ = "the sentence model's tokenizer isn't in " + dir_;
            return {};
        }
        if (!text_) {
            auto m = std::make_unique<Model>();
            m->session = openSession((fs::path(dir_) / "text.onnx").string(), threads_);
            text_ = std::move(m);
        }
        // open_clip's layout: start, the tokens, end, then padding to 256.
        constexpr int64_t kLen = 256, kPad = 50258, kBos = 50259, kEos = 50257;
        std::vector<int64_t> ids(sentences.size() * kLen, kPad);
        for (size_t s = 0; s < sentences.size(); s++) {
            auto t = tok_.encode(sentences[s]);
            if (t.size() > kLen - 2) t.resize(kLen - 2);
            int64_t* row = ids.data() + s * kLen;
            row[0] = kBos;
            for (size_t i = 0; i < t.size(); i++) row[i + 1] = t[i];
            row[t.size() + 1] = kEos;
        }
        const int64_t shape[2] = {static_cast<int64_t>(sentences.size()), kLen};
        Ort::MemoryInfo mem = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
        Ort::Value input = Ort::Value::CreateTensor<int64_t>(mem, ids.data(), ids.size(), shape, 2);
        const char* in[] = {"tokens"};
        const char* out[] = {"embedding"};
        auto r = text_->session->Run(Ort::RunOptions{nullptr}, in, &input, 1, out, 1);
        const float* e = r[0].GetTensorData<float>();
        const size_t dim = static_cast<size_t>(r[0].GetTensorTypeAndShapeInfo().GetShape()[1]);
        std::vector<std::vector<float>> vecs(sentences.size());
        for (size_t s = 0; s < sentences.size(); s++) vecs[s].assign(e + s * dim, e + (s + 1) * dim);
        textUsed_ = std::chrono::steady_clock::now();
        return vecs;
    } catch (const std::exception& e) {
        problem_ = std::string("the sentence model failed: ") + e.what();
        return {};
    }
#endif
}

std::vector<float> Clap::audio(std::vector<float> wave) {
#ifndef SIDECAR_HAS_ONNX
    return {};
#else
    const size_t want = static_cast<size_t>(kRate) * kClipSeconds;
    if (wave.empty()) return {};
    // The exported model is fixed to 20 s (8 × 126 patches): a short clip is looped to fill it.
    if (wave.size() < want) {
        const size_t n = wave.size();
        wave.resize(want);
        for (size_t i = n; i < want; i++) wave[i] = wave[i % n];
    }
    wave.resize(want);
    size_t frames = 0, count = 0;
    const auto mel = dsp::logMel(wave, frames);
    std::vector<int64_t> coords;
    auto patches = dsp::patches(mel, frames, coords, count);
    std::lock_guard<std::mutex> g(m_);
    audioUsed_ = std::chrono::steady_clock::now();
    try {
        if (!audio_) {
            auto m = std::make_unique<Model>();
            m->session = openSession((fs::path(dir_) / "audio.onnx").string(), threads_);
            audio_ = std::move(m);
        }
        Ort::MemoryInfo mem = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
        const int64_t pShape[3] = {1, static_cast<int64_t>(count), 256};
        const int64_t cShape[3] = {1, static_cast<int64_t>(count), 2};
        const int64_t vShape[2] = {1, static_cast<int64_t>(count)};
        std::unique_ptr<bool[]> valid(new bool[count]);
        for (size_t i = 0; i < count; i++) valid[i] = true;
        // Only the inputs the model has (the exported one keeps the patch grid inside: no patch_coord).
        std::vector<Ort::Value> in;
        std::vector<std::string> names;
        Ort::AllocatorWithDefaultOptions alloc;
        for (size_t i = 0; i < audio_->session->GetInputCount(); i++) {
            const std::string name = audio_->session->GetInputNameAllocated(i, alloc).get();
            if (name == "patches") in.push_back(Ort::Value::CreateTensor<float>(mem, patches.data(), patches.size(), pShape, 3));
            else if (name == "patch_coord") in.push_back(Ort::Value::CreateTensor<int64_t>(mem, coords.data(), coords.size(), cShape, 3));
            else if (name == "patch_valid") in.push_back(Ort::Value::CreateTensor<bool>(mem, valid.get(), count, vShape, 2));
            else continue;
            names.push_back(name);
        }
        std::vector<const char*> inNames;
        for (const auto& n : names) inNames.push_back(n.c_str());
        const char* outNames[] = {"embedding"};
        auto r = audio_->session->Run(Ort::RunOptions{nullptr}, inNames.data(), in.data(), in.size(), outNames, 1);
        const float* e = r[0].GetTensorData<float>();
        const size_t dim = static_cast<size_t>(r[0].GetTensorTypeAndShapeInfo().GetShape()[1]);
        std::vector<float> v(e, e + dim);
        normalize(v.data(), v.size());
        audioUsed_ = std::chrono::steady_clock::now();
        return v;
    } catch (const std::exception& e) {
        problem_ = std::string("the song model failed: ") + e.what();
        return {};
    }
#endif
}

} // namespace sidecar
