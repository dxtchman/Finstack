// Sound for the DJ's lines: joining sentences with short pauses, evening the loudness out, WAV files.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sidecar::audio {

// Sentences one after another with a short silence between, each faded in and out over a few milliseconds so the
// joins don't click.
std::vector<float> join(const std::vector<std::vector<float>>& parts, int rate, double gapSeconds = 0.22);

// The loudness (an integrated, gated measure close to LUFS) brought to target, without clipping.
void normalize(std::vector<float>& samples, int rate, double targetLufs = -16.0);

// A 16-bit mono WAV file of the samples.
std::string wav(const std::vector<float>& samples, int rate);

} // namespace sidecar::audio
