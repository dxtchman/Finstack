// Room tuning for speakers, as the Sonica app has it (like Sonos Trueplay): a sweep from 20 Hz to 20 kHz is played
// through the speaker and recorded with the phone's microphone. Comparing the two shows what the speaker and the room
// do to the sound, and a gentle correction evens it out. It becomes this output's correction, like a headphone's
// AutoEQ profile. The phone plays and records (music.roomTune.sweep); the core works it out (music.roomTune.analyze).
//
// Careful by design: boosts are capped at +4 dB, nothing is boosted below where the speaker stops playing, bands
// buried in background noise are left alone, and above 8 kHz the correction fades out (phone microphones aren't
// reliable up there).
#pragma once

#include <stdexcept>
#include <string>
#include <vector>

#include "sonica/autoeq.hpp"

namespace finstack::room_tune {

constexpr int kRate = 48000;
constexpr int kPre = kRate;                       // 1 s of the room's own noise before the sweep
constexpr int kPost = kRate * 12 / 10;            // and 1.2 s of it ringing out after
constexpr int kSweepSamples = kRate * 6;          // 6 s

struct TooQuiet : std::runtime_error {
    TooQuiet() : std::runtime_error("Couldn't hear the sweep. Turn the volume up, bring the phone closer and try again.") {}
};

struct Result {
    std::vector<float> measured, corrected;  // on grid(): what was measured, and with the correction
    sonica::AutoEqProfile profile;
    std::string summary;
};

// The EQ graph's frequencies: 120 points 1/12 octave apart, 20 Hz to 20 kHz.
const std::vector<float>& grid();

// A logarithmic sine sweep, 20 Hz to 20 kHz, at about -9 dBFS with 50 ms fades at both ends.
std::vector<double> sweep();

// From a recording (starting with kPre samples of the room alone) and what was played at the same time (the sweep
// placed at kPre, zeros elsewhere): the room's response and the correction for it. Throws TooQuiet.
Result analyze(const std::vector<double>& recording, const std::vector<double>& played, const std::string& routeName);

// Peaking filters that follow goal (dB on grid()): the biggest difference first, each as wide as it is.
std::vector<sonica::AutoEqFilter> fit(const std::vector<double>& goal, int maxFilters = 12, double minDb = 1.0);

// |FFT|² of x, zero-padded to size (a power of two); size/2 bins.
std::vector<double> power(const std::vector<double>& x, size_t size);

} // namespace finstack::room_tune
