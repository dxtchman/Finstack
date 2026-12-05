// Time stretch: plays sound faster or slower without changing its pitch (WSOLA, the way SoundTouch's TDStretch
// does it). The sound is cut into overlapping pieces; each next piece is taken from where the input has moved
// on by tempo × the output's step, nudged within a small window to where it lines up best with the end of the
// last piece, and the two are crossfaded. Pitch is changed by stretching and then resampling (the player does
// that part).
//
// Stereo, interleaved floats. At tempo 1 it isn't used at all, so the sound stays untouched.
#pragma once

#include <vector>

namespace sonica {

class Stretch {
public:
    /** rate: the sound's sample rate (sets the piece, search and overlap lengths). */
    void configure(int rate);
    /** Output length = input length / tempo: 2 plays twice as fast. Clamped to 0.25..4. */
    void setTempo(double tempo);
    double tempo() const { return tempo_; }

    void push(const float* src, int frames);
    /** Up to max frames of stretched sound into dst at frame `at`; returns how many. */
    int pull(float* dst, int max, int at = 0);
    int available() const { return static_cast<int>(out_.size() / 2) - outRead_; }
    /** Input frames taken in but not yet turned into output (for the song position). */
    int pendingInput() const { return static_cast<int>(in_.size() / 2) - inRead_; }
    /** The song is over: what's left goes out as it is. */
    void drain();
    void reset();

private:
    void process();
    int bestOffset(const float* in) const;

    int rate_ = 44100;
    double tempo_ = 1.0;
    int seq_ = 0;      // a piece's length
    int overlap_ = 0;  // how much two pieces overlap
    int seek_ = 0;     // how far a piece may be nudged
    double skipFrac_ = 0;
    std::vector<float> in_, out_, mid_;
    int inRead_ = 0, outRead_ = 0;
    bool haveMid_ = false;
};

} // namespace sonica
