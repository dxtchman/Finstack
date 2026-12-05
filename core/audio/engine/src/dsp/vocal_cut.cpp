#include "sonica/dsp/vocal_cut.hpp"

#include <algorithm>

namespace sonica {

void VocalCut::configure(double sampleRate) {
    if (sampleRate == sr_) return;
    sr_ = sampleRate;
    Biquad::highpass(hp_, 120.0, sr_);
    Biquad::lowpass(lp_, std::min(9000.0, sr_ * 0.45), sr_);
    reset();
}

void VocalCut::reset() {
    for (double& v : s_) v = 0;
}

void VocalCut::process(float* buf, int frames, float level) {
    const double target = std::clamp(static_cast<double>(level), 0.0, 1.0);
    const double glide = 22.0 / sr_;
    for (int i = 0; i < frames; i++) {
        now_ += (target - now_) * glide;
        const double l = buf[i * 2], r = buf[i * 2 + 1];
        const double mid = (l + r) * 0.5;
        // The voice's range of the middle (transposed direct form II, as the sound chain's filters).
        double y = hp_[0] * mid + s_[0];
        s_[0] = hp_[1] * mid - hp_[3] * y + s_[1];
        s_[1] = hp_[2] * mid - hp_[4] * y;
        const double band = lp_[0] * y + s_[2];
        s_[2] = lp_[1] * y - lp_[3] * band + s_[3];
        s_[3] = lp_[2] * y - lp_[4] * band;
        const double cut = (1.0 - now_) * band;
        buf[i * 2] = static_cast<float>(l - cut);
        buf[i * 2 + 1] = static_cast<float>(r - cut);
    }
}

} // namespace sonica
