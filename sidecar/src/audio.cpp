#include "audio.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace sidecar::audio {

std::vector<float> join(const std::vector<std::vector<float>>& parts, int rate, double gapSeconds) {
    std::vector<float> out;
    const size_t gap = static_cast<size_t>(gapSeconds * rate);
    const size_t fade = static_cast<size_t>(0.004 * rate);
    for (size_t p = 0; p < parts.size(); p++) {
        if (parts[p].empty()) continue;
        if (!out.empty()) out.insert(out.end(), gap, 0.0f);
        const size_t start = out.size();
        out.insert(out.end(), parts[p].begin(), parts[p].end());
        const size_t n = parts[p].size();
        for (size_t i = 0; i < std::min(fade, n); i++) {
            const float g = static_cast<float>(i) / static_cast<float>(fade);
            out[start + i] *= g;
            out[start + n - 1 - i] *= g;
        }
    }
    return out;
}

void normalize(std::vector<float>& samples, int rate, double targetLufs) {
    if (samples.empty() || rate <= 0) return;
    // A simplified BS.1770: the high-shelf "head" weighting and the low cut, then 400 ms blocks gated at -70 LUFS and
    // at 10 dB under their own average.
    std::vector<double> w(samples.size());
    {
        const double fs = rate;
        // Pre-filter (high shelf, +4 dB above ~1.5 kHz) and RLB (high pass ~38 Hz), as biquads designed for fs.
        const auto biquad = [&](const double b[3], const double a[3]) {
            double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
            for (size_t i = 0; i < w.size(); i++) {
                const double x = w[i];
                const double y = b[0] * x + b[1] * x1 + b[2] * x2 - a[1] * y1 - a[2] * y2;
                x2 = x1, x1 = x, y2 = y1, y1 = y;
                w[i] = y;
            }
        };
        for (size_t i = 0; i < samples.size(); i++) w[i] = samples[i];
        {
            const double f0 = 1681.974450955533, g = 3.999843853973347, q = 0.7071752369554196;
            const double k = std::tan(M_PI * f0 / fs), vh = std::pow(10.0, g / 20.0), vb = std::pow(vh, 0.4996667741545416);
            const double a0 = 1.0 + k / q + k * k;
            const double b[3] = {(vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0};
            const double a[3] = {1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0};
            biquad(b, a);
        }
        {
            const double f0 = 38.13547087602444, q = 0.5003270373238773;
            const double k = std::tan(M_PI * f0 / fs);
            const double a0 = 1.0 + k / q + k * k;
            const double b[3] = {1.0, -2.0, 1.0};
            const double a[3] = {1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0};
            biquad(b, a);
        }
    }
    const size_t block = static_cast<size_t>(0.4 * rate), hop = block / 4;
    std::vector<double> powers;
    for (size_t s = 0; s + block <= w.size(); s += hop) {
        double sum = 0;
        for (size_t i = s; i < s + block; i++) sum += w[i] * w[i];
        powers.push_back(sum / static_cast<double>(block));
    }
    if (powers.empty()) {
        double sum = 0;
        for (double v : w) sum += v * v;
        powers.push_back(sum / static_cast<double>(w.size()));
    }
    const auto lufs = [](double p) { return -0.691 + 10.0 * std::log10(std::max(p, 1e-12)); };
    double total = 0;
    int count = 0;
    for (double p : powers)
        if (lufs(p) > -70.0) total += p, count++;
    if (count == 0) return;
    const double relGate = lufs(total / count) - 10.0;
    total = 0, count = 0;
    for (double p : powers)
        if (lufs(p) > relGate) total += p, count++;
    if (count == 0) return;
    const double now = lufs(total / count);
    double gain = std::pow(10.0, (targetLufs - now) / 20.0);
    float peak = 0;
    for (float v : samples) peak = std::max(peak, std::fabs(v));
    if (peak * gain > 0.98) gain = 0.98 / peak;
    for (float& v : samples) v = static_cast<float>(v * gain);
}

std::string wav(const std::vector<float>& samples, int rate) {
    std::string out;
    const uint32_t data = static_cast<uint32_t>(samples.size() * 2);
    const auto put32 = [&](uint32_t v) { out.append(reinterpret_cast<const char*>(&v), 4); };
    const auto put16 = [&](uint16_t v) { out.append(reinterpret_cast<const char*>(&v), 2); };
    out += "RIFF";
    put32(36 + data);
    out += "WAVEfmt ";
    put32(16);
    put16(1);
    put16(1);
    put32(static_cast<uint32_t>(rate));
    put32(static_cast<uint32_t>(rate * 2));
    put16(2);
    put16(16);
    out += "data";
    put32(data);
    for (float v : samples) {
        const int s = static_cast<int>(std::lround(std::clamp(v, -1.0f, 1.0f) * 32767.0f));
        put16(static_cast<uint16_t>(static_cast<int16_t>(s)));
    }
    return out;
}

} // namespace sidecar::audio
