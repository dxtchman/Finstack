#include "separator.hpp"

#include <algorithm>
#include <filesystem>

#include "dsp.hpp"
#include "onnx.hpp"

namespace sidecar {
namespace fs = std::filesystem;

#ifdef SIDECAR_HAS_ONNX
struct Separator::Model {
    std::unique_ptr<Ort::Session> session;
};
#else
struct Separator::Model {};
#endif

Separator::Separator(std::string modelDir, int threads) : dir_(std::move(modelDir)), threads_(threads) {}
Separator::~Separator() = default;

bool Separator::available() const {
#ifdef SIDECAR_HAS_ONNX
    return fs::exists(fs::path(dir_) / "vocals.onnx");
#else
    return false;
#endif
}

void Separator::unloadIfIdle(std::chrono::seconds idle) {
    std::lock_guard<std::mutex> g(m_);
    if (model_ && std::chrono::steady_clock::now() - used_ > idle) model_.reset();
}

bool Separator::loadLocked() {
    used_ = std::chrono::steady_clock::now();
    if (model_) return true;
#ifndef SIDECAR_HAS_ONNX
    problem_ = "this Sidecar was built without ONNX Runtime";
    return false;
#else
    if (!available()) {
        problem_ = "the vocals model isn't in " + dir_;
        return false;
    }
    try {
        auto m = std::make_unique<Model>();
        m->session = openSession((fs::path(dir_) / "vocals.onnx").string(), threads_);
        model_ = std::move(m);
        return true;
    } catch (const std::exception& e) {
        problem_ = std::string("the vocals model couldn't load: ") + e.what();
        return false;
    }
#endif
}

std::vector<float> Separator::chunk(const std::vector<float>& stereo) {
#ifndef SIDECAR_HAS_ONNX
    return {};
#else
    std::lock_guard<std::mutex> g(m_);
    if (!loadLocked() || stereo.size() != kChunk * 2) return {};
    const size_t bins = kFft / 2 + 1;
    // Each channel's spectrum.
    std::vector<float> ch(kChunk);
    std::vector<dsp::cfloat> spec[2];
    size_t frames = 0;
    for (int c = 0; c < 2; c++) {
        for (size_t i = 0; i < kChunk; i++) ch[i] = stereo[i * 2 + static_cast<size_t>(c)];
        spec[c] = dsp::stft(ch.data(), kChunk, kFft, kHop, frames);
    }
    // The model's input: [1, F*2, T, 2], frequency-major with left/right interleaved, then real/imaginary.
    std::vector<float> input(bins * 2 * frames * 2);
    for (size_t f = 0; f < bins; f++)
        for (int c = 0; c < 2; c++)
            for (size_t t = 0; t < frames; t++) {
                const dsp::cfloat v = spec[c][t * bins + f];
                float* d = input.data() + (((f * 2 + static_cast<size_t>(c)) * frames + t) * 2);
                d[0] = v.real();
                d[1] = v.imag();
            }
    try {
        Ort::MemoryInfo mem = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
        const int64_t shape[4] = {1, static_cast<int64_t>(bins * 2), static_cast<int64_t>(frames), 2};
        Ort::Value in = Ort::Value::CreateTensor<float>(mem, input.data(), input.size(), shape, 4);
        const char* inNames[] = {"stft"};
        const char* outNames[] = {"vocals"};
        auto r = model_->session->Run(Ort::RunOptions{nullptr}, inNames, &in, 1, outNames, 1);
        const float* o = r[0].GetTensorData<float>();
        std::vector<float> out(kChunk * 2, 0.f);
        for (int c = 0; c < 2; c++) {
            std::vector<dsp::cfloat> s(frames * bins);
            for (size_t f = 0; f < bins; f++)
                for (size_t t = 0; t < frames; t++) {
                    const float* v = o + (((f * 2 + static_cast<size_t>(c)) * frames + t) * 2);
                    s[t * bins + f] = f == 0 ? dsp::cfloat(0.f, 0.f) : dsp::cfloat(v[0], v[1]);  // no DC
                }
            const auto y = dsp::istft(s, frames, kFft, kHop);
            for (size_t i = 0; i < kChunk && i < y.size(); i++) out[i * 2 + static_cast<size_t>(c)] = y[i];
        }
        used_ = std::chrono::steady_clock::now();
        return out;
    } catch (const std::exception& e) {
        problem_ = std::string("the vocals model failed: ") + e.what();
        return {};
    }
#endif
}

std::vector<float> Separator::vocals(const std::vector<float>& stereo, const std::function<void(double)>& progress) {
    const size_t n = stereo.size() / 2, fade = kChunk / 8, step = kChunk - fade, pad = fade;
    // Padded: fade before, fade + a chunk after.
    std::vector<float> x((n + 2 * pad + kChunk) * 2, 0.f);
    std::copy(stereo.begin(), stereo.begin() + static_cast<std::ptrdiff_t>(n * 2), x.begin() + static_cast<std::ptrdiff_t>(pad * 2));
    const size_t total = x.size() / 2;
    std::vector<size_t> starts;
    for (size_t s = 0; s + kChunk <= total; s += step) starts.push_back(s);
    std::vector<float> window(kChunk, 1.f);
    for (size_t i = 0; i < fade; i++) {
        const float r = static_cast<float>(i + 1) / static_cast<float>(fade + 1);
        window[i] = r;
        window[kChunk - 1 - i] = r;
    }
    std::vector<float> out(total * 2, 0.f), weight(total, 0.f), piece(kChunk * 2);
    for (size_t k = 0; k < starts.size(); k++) {
        const size_t s = starts[k];
        std::copy(x.begin() + static_cast<std::ptrdiff_t>(s * 2), x.begin() + static_cast<std::ptrdiff_t>((s + kChunk) * 2), piece.begin());
        const auto y = chunk(piece);
        if (y.empty()) return {};
        for (size_t i = 0; i < kChunk; i++) {
            out[(s + i) * 2] += y[i * 2] * window[i];
            out[(s + i) * 2 + 1] += y[i * 2 + 1] * window[i];
            weight[s + i] += window[i];
        }
        if (progress) progress(std::min(0.95, static_cast<double>(k + 1) / static_cast<double>(starts.size())));
    }
    std::vector<float> v(n * 2);
    for (size_t i = 0; i < n; i++) {
        const float w = std::max(weight[pad + i], 1e-3f);
        v[i * 2] = out[(pad + i) * 2] / w;
        v[i * 2 + 1] = out[(pad + i) * 2 + 1] / w;
    }
    return v;
}

} // namespace sidecar
