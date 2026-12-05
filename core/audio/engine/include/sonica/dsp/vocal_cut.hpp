// Sing mode's vocal cut: lead vocals almost always sit in the middle of a stereo mix, so the middle (what both
// speakers share) is turned down in the voice's range, about 120 Hz to 9 kHz, leaving the bass, the cymbals and
// anything off to the sides alone. Works best on studio recordings; mono songs can't be separated this way.
// Stereo, interleaved floats, in place. At level 1 it isn't used, so the sound stays untouched.
#pragma once

#include "sonica/dsp/biquad.hpp"

namespace sonica {

class VocalCut {
public:
    void configure(double sampleRate);
    /** level: how loud the vocals stay, 0 (gone) to 1 (as recorded); glided so changing it doesn't click. */
    void process(float* buf, int frames, float level);
    void reset();

private:
    // Two filters in a row on the middle: a high-pass at 120 Hz, then a low-pass at 9 kHz.
    BiquadCoef hp_{}, lp_{};
    double s_[4] = {};
    double now_ = 1.0;
    double sr_ = 0;
};

} // namespace sonica
