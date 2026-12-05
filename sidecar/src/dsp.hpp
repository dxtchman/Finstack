// The signal maths the models need, matching PyTorch: FFTs, a centred STFT and its inverse (torch.stft / istft with a
// periodic Hann window and reflect padding), and CLAP2's log-mel front end and patches (open_clip's dsp.py and
// naflex_audio.py).
#pragma once

#include <complex>
#include <cstddef>
#include <vector>

namespace sidecar::dsp {

using cfloat = std::complex<float>;

// A complex FFT of one power-of-two size.
class Fft {
public:
    explicit Fft(size_t n);
    size_t size() const { return n_; }
    void forward(std::vector<cfloat>& x) const;  // in place
    void inverse(std::vector<cfloat>& x) const;  // in place, scaled by 1/n
private:
    void run(std::vector<cfloat>& x, bool inv) const;
    size_t n_;
    std::vector<size_t> rev_;
    std::vector<cfloat> tw_;
};

std::vector<float> hannPeriodic(size_t n);

// torch.stft(x, n_fft, hop, window=hann(n_fft), center=True, pad_mode="reflect", return_complex=True):
// frames × (n_fft/2 + 1), frame-major.
std::vector<cfloat> stft(const float* x, size_t len, size_t nFft, size_t hop, size_t& frames);
// torch.istft(..., center=True, length=hop*(frames-1)) for an STFT laid out as stft() returns it.
std::vector<float> istft(const std::vector<cfloat>& spec, size_t frames, size_t nFft, size_t hop);

// CLAP2's log-mel: 32 kHz mono in, (frames × 128) out, time-major, in dB.
std::vector<float> logMel(const std::vector<float>& wave, size_t& frames);
// NaFlex patches of 16 × 16 from a (frames × 128) log-mel: (8 × ceil(frames/16)) × 256, freq-major, the last time
// patch filled with the clip's smallest value. coords: (freq, time) per patch.
std::vector<float> patches(const std::vector<float>& mel, size_t frames, std::vector<int64_t>& coords, size_t& count);

} // namespace sidecar::dsp
