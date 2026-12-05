#include "dsp.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace sidecar::dsp {
namespace {
constexpr double kPi = 3.14159265358979323846;
}

Fft::Fft(size_t n) : n_(n), rev_(n), tw_(n / 2) {
    size_t bits = 0;
    while ((size_t{1} << bits) < n) bits++;
    for (size_t i = 0; i < n; i++) {
        size_t r = 0;
        for (size_t b = 0; b < bits; b++)
            if (i & (size_t{1} << b)) r |= size_t{1} << (bits - 1 - b);
        rev_[i] = r;
    }
    for (size_t k = 0; k < n / 2; k++)
        tw_[k] = cfloat(static_cast<float>(std::cos(-2 * kPi * k / n)), static_cast<float>(std::sin(-2 * kPi * k / n)));
}

void Fft::run(std::vector<cfloat>& x, bool inv) const {
    for (size_t i = 0; i < n_; i++)
        if (i < rev_[i]) std::swap(x[i], x[rev_[i]]);
    for (size_t len = 2; len <= n_; len <<= 1) {
        const size_t half = len / 2, step = n_ / len;
        for (size_t i = 0; i < n_; i += len)
            for (size_t k = 0; k < half; k++) {
                cfloat w = tw_[k * step];
                if (inv) w = std::conj(w);
                const cfloat u = x[i + k], v = x[i + k + half] * w;
                x[i + k] = u + v;
                x[i + k + half] = u - v;
            }
    }
}

void Fft::forward(std::vector<cfloat>& x) const { run(x, false); }
void Fft::inverse(std::vector<cfloat>& x) const {
    run(x, true);
    const float s = 1.0f / static_cast<float>(n_);
    for (auto& v : x) v *= s;
}

std::vector<float> hannPeriodic(size_t n) {
    std::vector<float> w(n);
    for (size_t i = 0; i < n; i++) w[i] = static_cast<float>(0.5 - 0.5 * std::cos(2 * kPi * i / n));
    return w;
}

std::vector<cfloat> stft(const float* x, size_t len, size_t nFft, size_t hop, size_t& frames) {
    const size_t pad = nFft / 2;
    // Reflect padding (needs len > pad).
    std::vector<float> p(len + 2 * pad);
    for (size_t i = 0; i < pad; i++) p[i] = x[std::min(len - 1, pad - i)];
    std::copy(x, x + len, p.begin() + static_cast<std::ptrdiff_t>(pad));
    for (size_t i = 0; i < pad; i++) p[pad + len + i] = x[len >= i + 2 ? len - 2 - i : 0];
    frames = 1 + len / hop;
    const size_t bins = nFft / 2 + 1;
    const auto win = hannPeriodic(nFft);
    const Fft fft(nFft);
    std::vector<cfloat> out(frames * bins), buf(nFft);
    for (size_t t = 0; t < frames; t++) {
        const float* f = p.data() + t * hop;
        for (size_t i = 0; i < nFft; i++) buf[i] = cfloat(f[i] * win[i], 0.f);
        fft.forward(buf);
        std::copy(buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(bins), out.begin() + static_cast<std::ptrdiff_t>(t * bins));
    }
    return out;
}

std::vector<float> istft(const std::vector<cfloat>& spec, size_t frames, size_t nFft, size_t hop) {
    const size_t bins = nFft / 2 + 1, pad = nFft / 2;
    const size_t full = nFft + hop * (frames - 1);
    const auto win = hannPeriodic(nFft);
    const Fft fft(nFft);
    std::vector<float> y(full, 0.f), env(full, 0.f);
    std::vector<cfloat> buf(nFft);
    for (size_t t = 0; t < frames; t++) {
        const cfloat* s = spec.data() + t * bins;
        for (size_t k = 0; k < bins; k++) buf[k] = s[k];
        for (size_t k = bins; k < nFft; k++) buf[k] = std::conj(s[nFft - k]);
        buf[0] = cfloat(buf[0].real(), 0.f);
        buf[nFft / 2] = cfloat(buf[nFft / 2].real(), 0.f);
        fft.inverse(buf);
        for (size_t i = 0; i < nFft; i++) {
            y[t * hop + i] += buf[i].real() * win[i];
            env[t * hop + i] += win[i] * win[i];
        }
    }
    const size_t len = hop * (frames - 1);
    std::vector<float> out(len);
    for (size_t i = 0; i < len; i++) {
        const float e = env[pad + i];
        out[i] = e > 1e-11f ? y[pad + i] / e : 0.f;
    }
    return out;
}

std::vector<float> logMel(const std::vector<float>& wave, size_t& frames) {
    constexpr size_t kFft = 1024, kHop = 320, kMels = 128, kBins = kFft / 2 + 1;
    constexpr double kRate = 32000, kFmin = 50, kFmax = 16000;
    static const std::vector<float> bank = [] {
        // HTK mel, triangles from linspace in mel, unnormalised (torchaudio's melscale_fbanks).
        const auto hzToMel = [](double f) { return 2595.0 * std::log10(1.0 + f / 700.0); };
        const auto melToHz = [](double m) { return 700.0 * (std::pow(10.0, m / 2595.0) - 1.0); };
        std::vector<double> allFreqs(kBins), fPts(kMels + 2);
        for (size_t i = 0; i < kBins; i++) allFreqs[i] = (kRate / 2) * static_cast<double>(i) / (kBins - 1);
        const double m0 = hzToMel(kFmin), m1 = hzToMel(kFmax);
        for (size_t i = 0; i < kMels + 2; i++) fPts[i] = melToHz(m0 + (m1 - m0) * static_cast<double>(i) / (kMels + 1));
        std::vector<float> fb(kBins * kMels);
        for (size_t f = 0; f < kBins; f++)
            for (size_t m = 0; m < kMels; m++) {
                const double down = -(fPts[m] - allFreqs[f]) / (fPts[m + 1] - fPts[m]);
                const double up = (fPts[m + 2] - allFreqs[f]) / (fPts[m + 2] - fPts[m + 1]);
                fb[f * kMels + m] = static_cast<float>(std::max(0.0, std::min(down, up)));
            }
        return fb;
    }();
    const auto spec = stft(wave.data(), wave.size(), kFft, kHop, frames);
    std::vector<float> mel(frames * kMels);
    std::vector<float> power(kBins);
    for (size_t t = 0; t < frames; t++) {
        for (size_t k = 0; k < kBins; k++) power[k] = std::norm(spec[t * kBins + k]);
        for (size_t m = 0; m < kMels; m++) {
            double acc = 0;
            for (size_t k = 0; k < kBins; k++) acc += static_cast<double>(power[k]) * bank[k * kMels + m];
            mel[t * kMels + m] = static_cast<float>(10.0 * std::log10(std::max(acc, 1e-10)));
        }
    }
    return mel;
}

std::vector<float> patches(const std::vector<float>& mel, size_t frames, std::vector<int64_t>& coords, size_t& count) {
    constexpr size_t kMels = 128, kPf = 16, kPt = 16, kF = kMels / kPf;
    const size_t tt = std::max<size_t>(1, (frames + kPt - 1) / kPt);
    const float floor = *std::min_element(mel.begin(), mel.end());
    // The padded mel: (tt*16 × 128).
    std::vector<float> m(tt * kPt * kMels, floor);
    std::copy(mel.begin(), mel.end(), m.begin());
    count = kF * tt;
    std::vector<float> out(count * kPf * kPt);
    coords.assign(count * 2, 0);
    // (C=1, Tt, p_t, F, p_f) -> (F, Tt, C, p_f, p_t): each patch is p_f rows of p_t values.
    for (size_t f = 0; f < kF; f++)
        for (size_t t = 0; t < tt; t++) {
            const size_t n = f * tt + t;
            float* dst = out.data() + n * kPf * kPt;
            for (size_t pf = 0; pf < kPf; pf++)
                for (size_t pt = 0; pt < kPt; pt++) dst[pf * kPt + pt] = m[(t * kPt + pt) * kMels + f * kPf + pf];
            coords[n * 2] = static_cast<int64_t>(f);
            coords[n * 2 + 1] = static_cast<int64_t>(t);
        }
    return out;
}

} // namespace sidecar::dsp
