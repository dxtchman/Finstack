#include "sonica/dsp/stretch.hpp"

#include <algorithm>
#include <cmath>

namespace sonica {

void Stretch::configure(int rate) {
    rate_ = rate > 0 ? rate : 44100;
    // SoundTouch's lengths for music: 82 ms pieces, nudged within 28 ms, overlapping by 12 ms.
    seq_ = rate_ * 82 / 1000;
    seek_ = rate_ * 28 / 1000;
    overlap_ = rate_ * 12 / 1000;
    reset();
}

void Stretch::setTempo(double tempo) { tempo_ = std::clamp(tempo, 0.25, 4.0); }

void Stretch::reset() {
    in_.clear();
    out_.clear();
    mid_.assign(static_cast<size_t>(overlap_) * 2, 0.f);
    inRead_ = outRead_ = 0;
    haveMid_ = false;
    skipFrac_ = 0;
}

void Stretch::push(const float* src, int frames) {
    in_.insert(in_.end(), src, src + static_cast<size_t>(frames) * 2);
    process();
}

int Stretch::pull(float* dst, int max, int at) {
    const int n = std::min(max, available());
    if (n <= 0) return 0;
    std::copy(out_.begin() + static_cast<long>(outRead_) * 2, out_.begin() + static_cast<long>(outRead_ + n) * 2,
              dst + static_cast<long>(at) * 2);
    outRead_ += n;
    if (outRead_ > 16384) {
        out_.erase(out_.begin(), out_.begin() + static_cast<long>(outRead_) * 2);
        outRead_ = 0;
    }
    return n;
}

void Stretch::drain() {
    // The overlap held back, then the input left over, as they are.
    if (haveMid_) out_.insert(out_.end(), mid_.begin(), mid_.end());
    out_.insert(out_.end(), in_.begin() + static_cast<long>(inRead_) * 2, in_.end());
    in_.clear();
    inRead_ = 0;
    haveMid_ = false;
}

// Where in the next seek_ frames the input lines up best with the held-back overlap: the most similar shape
// (normalised cross-correlation of the two channels' sum, every other frame to keep it cheap).
int Stretch::bestOffset(const float* in) const {
    if (!haveMid_) return 0;
    double best = -1e30;
    int bestAt = 0;
    for (int off = 0; off < seek_; off++) {
        double corr = 0, norm = 1e-9;
        for (int i = 0; i < overlap_; i += 2) {
            const float a = mid_[i * 2] + mid_[i * 2 + 1];
            const float b = in[(off + i) * 2] + in[(off + i) * 2 + 1];
            // Weighted towards the middle of the overlap, where the crossfade is even.
            const double w = static_cast<double>(i) * (overlap_ - i);
            corr += a * b * w;
            norm += b * b * w;
        }
        const double score = corr / std::sqrt(norm);
        if (score > best) {
            best = score;
            bestAt = off;
        }
    }
    return bestAt;
}

void Stretch::process() {
    // Enough for a piece and its search, and for the step on past it (fast tempos step further than a piece).
    const int need = std::max(seq_ + seek_, static_cast<int>(std::ceil(tempo_ * (seq_ - overlap_))) + 1);
    while (static_cast<int>(in_.size() / 2) - inRead_ >= need) {
        const float* in = in_.data() + static_cast<long>(inRead_) * 2;
        const int off = bestOffset(in);
        const float* piece = in + static_cast<long>(off) * 2;
        // The crossfade from the last piece's end into this one.
        if (haveMid_) {
            for (int i = 0; i < overlap_; i++) {
                const float t = static_cast<float>(i) / overlap_;
                for (int c = 0; c < 2; c++) out_.push_back(mid_[i * 2 + c] * (1 - t) + piece[i * 2 + c] * t);
            }
        } else {
            out_.insert(out_.end(), piece, piece + static_cast<long>(overlap_) * 2);
        }
        // The middle of the piece as it is; its end is held back to crossfade with the next.
        const int body = seq_ - 2 * overlap_;
        out_.insert(out_.end(), piece + static_cast<long>(overlap_) * 2, piece + static_cast<long>(overlap_ + body) * 2);
        std::copy(piece + static_cast<long>(seq_ - overlap_) * 2, piece + static_cast<long>(seq_) * 2, mid_.begin());
        haveMid_ = true;
        // Each step makes seq - overlap frames of output and moves the input on by tempo times as much.
        skipFrac_ += tempo_ * (seq_ - overlap_);
        const int skip = static_cast<int>(skipFrac_);
        skipFrac_ -= skip;
        inRead_ += skip;
    }
    if (inRead_ > 32768) {
        in_.erase(in_.begin(), in_.begin() + static_cast<long>(inRead_) * 2);
        inRead_ = 0;
    }
}

} // namespace sonica
