// The visualizer's readings (viz.hpp), ported from Sonicwave's LiveViz.
#include "viz.hpp"

#include <algorithm>
#include <cmath>

namespace finstack::viz {

namespace {

// A weight given for one 33 ms step, for a step of dtMs (so the movement is the same however often it's read).
float stepWeight(float w, double dtMs) {
    const double k = std::clamp(dtMs / 33.0, 0.25, 4.0);
    return static_cast<float>(1.0 - std::pow(1.0 - w, k));
}

} // namespace

void Live::update(const std::vector<float>& spectrum, bool moving, double dtMs) {
    const float rise = stepWeight(0.65f, dtMs), fall = stepWeight(0.15f, dtMs), slow = stepWeight(0.03f, dtMs);
    for (int i = 0; i < kBands; i++) {
        const float v = moving && !spectrum.empty() ? spectrum[static_cast<size_t>(i) * spectrum.size() / kBands] : 0.f;
        raw_[i] = v > raw_[i] ? raw_[i] + (v - raw_[i]) * rise : raw_[i] + (v - raw_[i]) * fall;
        avg_[i] = avg_[i] + (raw_[i] - avg_[i]) * slow;
        const float punch = std::clamp((raw_[i] - avg_[i] * 0.8f) * 2.4f, 0.f, 1.f);
        levels_[i] = std::clamp(0.45f * raw_[i] + 0.55f * punch, 0.f, 1.f);
    }
}

float Live::energy() const {
    float sum = 0;
    for (float v : levels_) sum += v;
    return sum / kBands;
}

bool Live::still() const {
    return std::all_of(levels_.begin(), levels_.end(), [](float v) { return v <= 0.01f; });
}

std::vector<double> shape(const std::vector<double>& wave) {
    if (wave.empty()) return {};
    std::vector<double> sorted = wave;
    std::sort(sorted.begin(), sorted.end());
    const double lo = sorted[std::clamp<size_t>(static_cast<size_t>(sorted.size() * 0.1), 0, sorted.size() - 1)];
    const double hi = std::max(sorted.back(), lo + 0.01);
    std::vector<double> out(wave.size());
    for (size_t i = 0; i < wave.size(); i++)
        out[i] = 0.14 + 0.46 * std::pow(std::clamp((wave[i] - lo) / (hi - lo), 0.0, 1.0), 1.4);
    return out;
}

} // namespace finstack::viz
