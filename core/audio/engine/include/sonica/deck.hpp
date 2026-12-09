// The DJ Deck: two decks and a mixer, played by hand (not Automix). Each deck holds a whole song in memory (so
// cueing, looping, jumping and scratching are instant and exact), with its tempo, key lock, cue points, hot cues,
// loops and sync; the mixer has trim, three-band EQ, a filter and a fader for each deck, the crossfader, the master
// and the headphone cue. The music player plays the mix through its own output (Player::setExternal).
//
// Translated from Sonicwave's shared/dj (DjTrack.kt, DjDsp.kt, DjEngine.kt) with the same arithmetic, and its beat
// measuring (AnalysisCore.kt) for songs the analyzer hasn't measured.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "sonica/dsp/stretch.hpp"

namespace sonica::deck {

// ---------------------------------------------------------------------------------------------------------- curves

/** EQ knob (-1..1) to dB: down to a kill (-40 dB) on the left, +6 dB on the right, like a club mixer. */
double eqDb(float knob);
/** Filter knob (-1..1) to a cutoff: left sweeps a low-pass down to 120 Hz, right a high-pass up to 7 kHz. */
double filterHz(float knob);
/** Channel fader (0..1) to gain: a smooth, natural-sounding curve. */
float faderGain(float v);
/** Crossfader (-1 = all A, 1 = all B) to the two decks' gains: sharp cuts in at the very edges (for scratching),
 *  else both full in the middle and fading out toward the far side. */
std::pair<float, float> xfade(float x, bool sharp);

// --------------------------------------------------------------------------------------------------------- filters

/** One stereo biquad (transposed direct form II), redesigned only when its settings change. */
class Biquad {
public:
    void reset();
    /** Low or high shelf at f Hz, db gain. */
    void shelf(double f, double db, double sr, bool high);
    /** A bell at f Hz. */
    void peak(double f, double q, double db, double sr);
    /** Resonant low-pass (high false) or high-pass at f Hz; on false passes everything. */
    void pass(double f, double q, double sr, bool high, bool on);
    void process(float* buf, int frames);
    bool bypass = true;

private:
    void set(double n0, double n1, double n2, double d0, double d1, double d2);
    double b0_ = 1, b1_ = 0, b2_ = 0, a1_ = 0, a2_ = 0;
    double l1_ = 0, l2_ = 0, r1_ = 0, r2_ = 0;
    double key_ = -12345.678;
};

// ----------------------------------------------------------------------------------------------------------- track

/**
 * A song loaded on a deck: 16-bit stereo in memory, filled in by the loader while it decodes (the deck can play the
 * start before the end is in), with a three-band waveform (bass, mids, highs) and the beat grid. Written by one
 * loading thread; read by anyone.
 */
class Track {
public:
    Track();
    /** Twenty minutes at 48 kHz: longer recordings (whole DJ sets) only load their first twenty minutes. */
    static constexpr int64_t kMaxFrames = 20LL * 60 * 48000;

    /** Once, when the decoder knows the format. expectedMs: the song's length, for the estimate of its end. */
    void begin(int sampleRate, int64_t expectedMs);
    /** Adds decoded stereo (interleaved floats). */
    void append(const float* stereo, int frames);
    /** All of it is in (or it stopped): the length is final and the auto gain is worked out. */
    void finish();

    int rate() const { return rate_.load(std::memory_order_acquire); }
    /** Frames decoded so far. */
    int loaded() const { return loaded_.load(std::memory_order_acquire); }
    /** The song's length in frames: an estimate from its duration until it's all decoded. */
    int total() const { return total_.load(std::memory_order_acquire); }
    bool done() const { return done_.load(std::memory_order_acquire); }

    /** One sample (-1..1) of frame i (0 outside what's loaded), channel c. */
    float sample(int i, int c) const;
    /** Frame pos (fractional), both channels into out[0..1], smoothly between samples (4-point Hermite). */
    void interp(double pos, float* out) const;

    /** Waveform: per waveStep() frames, the loudest bass, mid and high (0..255), three bytes a step. */
    int waveSteps() const { return waveSteps_.load(std::memory_order_acquire); }
    int waveStep() const { return waveStep_; }
    const uint8_t* wave() const { return wave_.get(); }

    /** Sets the beat grid from a beat length and one beat's time (ms), counted the way DJs do (78–175 BPM). */
    void setGrid(double periodMs, double phaseMs);
    /** Frames per beat (0 = not known yet) and the frame of one beat. */
    double period() const { return period_.load(std::memory_order_acquire); }
    double phase() const { return phase_.load(std::memory_order_acquire); }
    double bpm() const;
    /** Gain (dB) that brings the song to a common loudness, like the auto gain on DJ software. */
    float autoGainDb() const { return autoGainDb_.load(std::memory_order_acquire); }
    double sec(double frames) const { return frames / rate(); }

private:
    void analyze(float x);

    static constexpr int kChunk = 1 << 16;
    std::atomic<int> rate_{44100};
    std::atomic<int> loaded_{0};
    std::atomic<int> total_{0};
    std::atomic<bool> done_{false};
    std::vector<std::unique_ptr<int16_t[]>> chunks_;
    std::unique_ptr<uint8_t[]> wave_;
    size_t waveCap_ = 0;
    std::atomic<int> waveSteps_{0};
    int waveStep_ = 294;
    std::atomic<double> period_{0};
    std::atomic<double> phase_{0};
    std::atomic<float> autoGainDb_{0};
    // The waveform's analysis (the loader's thread only).
    float lowL_ = 0, bandL_ = 0, pkLow_ = 0, pkMid_ = 0, pkHigh_ = 0, aLow_ = 0, aHigh_ = 0;
    int stepAt_ = 0;
    double sumSq_ = 0;
    int64_t sumN_ = 0;
};

/** What measuring a song found: beat length and one beat's time in ms, energy 0..1. */
struct Measured {
    double periodMs = 0;
    double phaseMs = 0;
    float energy = -1;
};

/** Finds the tempo and beat grid of a song in memory from two 40 s windows (the analyzer's own measuring). Nothing
 *  when it's too short or has no beat to find. */
std::optional<Measured> measure(const Track& t);

// ------------------------------------------------------------------------------------------------------------ deck

/** One deck: its song, where it's playing, its tempo, cue points, loops and sync, and its channel on the mixer. */
struct Deck {
    std::shared_ptr<Track> track;
    /** Where it's playing, in the song's own frames. */
    double pos = 0;
    bool playing = false;
    /** Tempo fader, -1..1 across range. */
    float tempo = 0;
    float range = 0.08f;
    /** Key lock: tempo changes don't change the pitch. */
    bool keylock = true;
    double cue = 0;
    std::array<double, 8> hot{-1, -1, -1, -1, -1, -1, -1, -1};
    double loopIn = -1, loopOut = -1;
    bool looping = false;
    double loopBeats = 4;
    bool sync = false;
    // The channel.
    float trim = 0, eqHi = 0, eqMid = 0, eqLo = 0, filter = 0, fader = 1;
    bool pfl = false;
    /** Level for the meters (0..1+), updated as it plays. */
    float vu = 0;

    // Moment to moment: nudging, scratching, holding cue.
    int nudge = 0;
    double nudgeNow = 0, jogBend = 0;
    bool touching = false;
    double scratchTarget = 0, scratchVel = 0;
    bool cueHeld = false;
    int hotHeld = -1;
    int releasing = 0;
    double phaseFix = 0;

    // Key lock.
    Stretch ts;
    int tsRate = 0;
    double fedPos = 0;
    std::vector<float> kBuf = std::vector<float>(8192);
    int kFrames = 0;
    double kFrac = 0;
    bool keylockOn = false;
    double kPos = 0;
    std::vector<float> feed = std::vector<float>(1024 * 2);

    Biquad lo, mid, hi, flt;

    /** Tempo as a multiplier (1 = the song's own). */
    double ratio() const { return 1.0 + tempo * range; }
    double bpmNow() const { return (track ? track->bpm() : 0.0) * ratio(); }
    bool hasGrid() const { return track && track->period() > 0; }
    /** Where it is in the beat (0..1), or -1 without a grid. */
    double beatFrac(double at) const;
    /** The beat nearest at (or the one at or before it when floor). */
    double snap(double at, bool floor = false) const;
    /** Anything making sound (or about to): playing, cue or a hot cue held, a hand on the platter. */
    bool sounding() const { return playing || cueHeld || hotHeld >= 0 || touching || releasing > 0; }
};

/** Everything the screens draw, copied out at once. */
struct DeckView {
    bool loaded = false;
    int rate = 44100;
    double pos = 0, total = 0, loadedFrames = 0;
    bool done = false;
    bool playing = false, cueHeld = false, keylock = true, sync = false, looping = false, pfl = false, touching = false;
    int hotHeld = -1;
    float tempo = 0, range = 0.08f;
    double ratio = 1, bpm = 0, bpmNow = 0, period = 0, phase = 0;
    double cue = 0;
    std::array<double, 8> hot{};
    double loopIn = -1, loopOut = -1, loopBeats = 4;
    float trim = 0, eqHi = 0, eqMid = 0, eqLo = 0, filter = 0, fader = 1, vu = 0, autoGainDb = 0;
    int waveSteps = 0, waveStep = 294;
};

struct MixView {
    std::array<DeckView, 2> decks;
    float crossfader = 0, master = 0.85f, cueMix = 0.5f, phones = 0.85f;
    bool sharpCurve = false, quantize = true;
    float vuL = 0, vuR = 0;
};

/**
 * The two decks and the mixer, mixed in one place. render() is called by whoever plays the sound (the music
 * player's mixer thread); everything else from any thread. All of it under one lock.
 */
class Mixer {
public:
    Mixer();

    /** Stereo out at outRate: frames frames. cue, when given, gets the headphones' mix (the decks with CUE on,
     *  blended with the master by cueMix). */
    void render(float* out, int frames, int outRate, float* cue = nullptr);

    // Loading.
    /** Whether a song may go on deck i now: a playing deck that can be heard isn't replaced (stop it or pull its
     *  fader down first), as on real decks. why: what to tell the DJ. */
    bool canLoad(int i, std::string* why) const;
    /** Puts track on deck i: stopped at the start, its cues, loops and sync cleared. */
    void load(int i, std::shared_ptr<Track> track);
    /** The cue points kept for this song (in its frames), if it's still on deck i. */
    void restoreCues(int i, const Track* track, double cue, const std::array<double, 8>& hot);
    /** Deck i's song (or null). */
    std::shared_ptr<Track> track(int i) const;

    // Transport.
    void play(int i);
    /** CUE pressed: playing, back to the cue point and stop; stopped, sets the cue here and plays while held. */
    void cueDown(int i);
    void cueUp(int i);
    /** A hot cue pad: sets it if empty, otherwise jumps there (keeping the beat when playing; previews while held
     *  when stopped). */
    void hotDown(int i, int n);
    void hotUp(int i, int n);
    void hotClear(int i, int n);
    /** Jumps to a point in the song (0..1). */
    void seekTo(int i, double fraction);
    /** Jumps beats beats (or that many half seconds without a grid), keeping a loop with it. */
    void beatJump(int i, double beats);

    // Loops.
    /** Loops beats beats from here (0: the deck's loop length; from the beat with quantize); again, it ends. */
    void autoLoop(int i, double beats = 0);
    /** A loop pad: that many beats, or off when that loop is on already. */
    void loopPad(int i, double beats);
    void loopHalve(int i);
    void loopDouble(int i);
    void loopIn(int i);
    void loopOut(int i);
    /** Reloop / exit: the last loop back on (jumping into it) or off. */
    void reloop(int i);
    void setLoopBeats(double beats);

    // Tempo, sync, nudge, jog.
    /** Tempo fader (-1..1). A synced deck's tempo is the other deck's, so it does nothing until sync is off. */
    void setTempo(int i, float v);
    /** One step = 0.1% of tempo. */
    void tempoBy(int i, int steps);
    void cycleRange(int i);
    void toggleKeylock(int i);
    /** Sync: this deck takes the other's tempo and beat. False (and why) when a song's beats aren't known. */
    bool toggleSync(int i, std::string* why);
    /** Nudge buttons (held): -1 slows the deck a little, 1 speeds it up, 0 lets go. */
    void nudge(int i, int dir);
    void jogTouch(int i, bool down);
    /** The jog wheel turned by revolutions. Touched: scratches (one turn = 1.8 s, a record at 33⅓). Not touched:
     *  bends the tempo while playing, or moves through the song while stopped. */
    void jog(int i, double revolutions);

    // The mixer.
    void setTrim(int i, float db);
    /** band 0 low, 1 mid, 2 high; -1..1. */
    void setEq(int i, int band, float v);
    /** EQ kill: a band all the way off, or back to the middle. */
    void killEq(int i, int band);
    void setFilter(int i, float v);
    void setFader(int i, float v);
    /** Headphone cue; returns whether it's on now. */
    bool togglePfl(int i);
    void setCrossfader(float v);
    /** -1, 0, 1: the crossfader glides that way while an arrow key is held. */
    void glideCrossfader(int dir);
    void toggleCurve();
    void setMaster(float v);
    void setCueMix(float v);
    void setPhones(float v);
    void toggleQuantize();
    bool quantize() const;

    /** Both decks stop (their songs stay loaded) and every held button lets go. */
    void stopAll();
    bool anyPlaying() const;
    /** A deck makes sound now (or a button that makes it is held). */
    bool anySounding() const;

    MixView view() const;
    /** Goes up when something shown changes (a song loaded, play, cue, loop, sync...). */
    int version() const { return version_.load(std::memory_order_acquire); }
    /** Whether deck i's cue points changed since the last call (to keep them with the song). */
    bool takeCuesChanged(int i);
    /** Deck i's cue point and hot cues now. */
    std::pair<double, std::array<double, 8>> cues(int i) const;
    /** The output rate render() was last called at (0 before). */
    int outRate() const;

private:
    void changed() { version_.fetch_add(1, std::memory_order_acq_rel); }
    void followSync(Deck& d, const Deck& other);
    std::optional<double> ratioFor(const Deck& d, const Deck& other) const;
    double phaseDiff(const Deck& d, const Deck& other) const;
    void renderDeck(Deck& d, float* buf, int n);
    void varispeed(Deck& d, const Track& t, float* buf, int n, double step);
    bool advanceOk(Deck& d, const Track& t, double p);
    void keylocked(Deck& d, const Track& t, float* buf, int n, double speed);
    void scratch(Deck& d, const Track& t, float* buf, int n, double step);
    void resizeLoop(int i, double by);
    void renderBlock(float* out, int n, float* cue);

    mutable std::mutex lock_;
    std::array<Deck, 2> decks_;
    float crossfader_ = 0, master_ = 0.85f, cueMix_ = 0.5f, phones_ = 0.85f;
    bool sharpCurve_ = false, quantize_ = true;
    int glide_ = 0;
    float vuL_ = 0, vuR_ = 0;
    int outRate_ = 0;
    std::array<bool, 2> cuesChanged_{false, false};
    std::atomic<int> version_{0};
    std::vector<float> bufA_, bufB_;
};

} // namespace sonica::deck
