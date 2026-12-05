// Reading and writing audio with FFmpeg's libraries: songs decoded to float at the rate and channels a model wants,
// and Sing mode's stems written as one 4-channel Ogg Opus file (music left/right, vocals left/right).
#pragma once

#include <string>
#include <vector>

namespace sidecar::media {

// Interleaved float samples of the file from start (seconds) for at most seconds (<= 0: to the end).
// Empty with error set when it can't be read.
std::vector<float> decode(const std::string& path, int rate, int channels, double start, double seconds, std::string* error);

// The file's length in seconds, or 0.
double duration(const std::string& path);

// music and vocals: interleaved stereo at rate. Written to path as Ogg Opus, 4 channels, kbps.
bool writeStems(const std::string& path, const std::vector<float>& music, const std::vector<float>& vocals, int rate,
                int kbps, std::string* error);

} // namespace sidecar::media
