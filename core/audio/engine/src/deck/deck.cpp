// The DJ Deck's sound: the song buffer, the filters and curves, and the two decks mixed. Translated from
// Sonicwave's DjTrack.kt, DjDsp.kt and DjEngine.kt.
#include "sonica/deck.hpp"

#include <algorithm>
#include <cmath>

namespace sonica::deck {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr int kBlock = 256;

float clampf(float v, float lo, float hi) { return std::min(std::max(v, lo), hi); }
} // namespace

// ---------------------------------------------------------------------------------------------------------- curves

double eqDb(float knob) {
    if (knob >= 0) return 6.0 * knob;
    if (knob <= -0.98f) return -40.0;
    return -26.0 * std::pow(static_cast<double>(-knob), 1.4);
}

double filterHz(float knob) {
    const double x = std::fabs(static_cast<double>(knob));
    return knob < 0 ? std::exp(std::log(20000.0) + (std::log(120.0) - std::log(20000.0)) * x)
                    : std::exp(std::log(20.0) + (std::log(7000.0) - std::log(20.0)) * x);
}

float faderGain(float v) { return v * v * (1.4f - 0.4f * v); }

std::pair<float, float> xfade(float x, bool sharp) {
    if (sharp) {
        const float a = clampf((1.f - x) / 0.08f, 0.f, 1.f);
        const float b = clampf((1.f + x) / 0.08f, 0.f, 1.f);
        return {a, b};
    }
    const float t = clampf((x + 1.f) / 2.f, 0.f, 1.f) * (static_cast<float>(kPi) / 2.f);
    // Both at full in the middle (+3 dB curve flattened), fading out toward the far side.
    return {std::min(std::cos(t) * 1.4142f, 1.f), std::min(std::sin(t) * 1.4142f, 1.f)};
}

// --------------------------------------------------------------------------------------------------------- filters

void Biquad::reset() { l1_ = l2_ = r1_ = r2_ = 0; }

void Biquad::set(double n0, double n1, double n2, double d0, double d1, double d2) {
    b0_ = n0 / d0;
    b1_ = n1 / d0;
    b2_ = n2 / d0;
    a1_ = d1 / d0;
    a2_ = d2 / d0;
}

void Biquad::shelf(double f, double db, double sr, bool high) {
    const double k = f * 7.0 + db + (high ? 0.5 : 0.0) + sr * 1e-9;
    if (k == key_) return;
    key_ = k;
    bypass = std::fabs(db) < 0.05;
    if (bypass) return;
    const double a = std::pow(10.0, db / 40.0);
    const double w = 2 * kPi * f / sr;
    const double cw = std::cos(w);
    const double alpha = std::sin(w) / (2 * (1 / std::sqrt(2.0)));
    const double sa = 2 * std::sqrt(a) * alpha;
    if (!high)
        set(a * ((a + 1) - (a - 1) * cw + sa), 2 * a * ((a - 1) - (a + 1) * cw), a * ((a + 1) - (a - 1) * cw - sa),
            (a + 1) + (a - 1) * cw + sa, -2 * ((a - 1) + (a + 1) * cw), (a + 1) + (a - 1) * cw - sa);
    else
        set(a * ((a + 1) + (a - 1) * cw + sa), -2 * a * ((a - 1) + (a + 1) * cw), a * ((a + 1) + (a - 1) * cw - sa),
            (a + 1) - (a - 1) * cw + sa, 2 * ((a - 1) - (a + 1) * cw), (a + 1) - (a - 1) * cw - sa);
}

void Biquad::peak(double f, double q, double db, double sr) {
    const double k = f * 3.0 + q * 11 + db + sr * 1e-9;
    if (k == key_) return;
    key_ = k;
    bypass = std::fabs(db) < 0.05;
    if (bypass) return;
    const double a = std::pow(10.0, db / 40.0);
    const double w = 2 * kPi * f / sr;
    const double alpha = std::sin(w) / (2 * q);
    const double cw = std::cos(w);
    set(1 + alpha * a, -2 * cw, 1 - alpha * a, 1 + alpha / a, -2 * cw, 1 - alpha / a);
}

void Biquad::pass(double f, double q, double sr, bool high, bool on) {
    const double k = !on ? -1.0 : f * 5.0 + q * 13 + (high ? 0.25 : 0.0) + sr * 1e-9;
    if (k == key_) return;
    if (!on) {
        key_ = k;
        bypass = true;
        return;
    }
    if (bypass) reset();
    key_ = k;
    bypass = false;
    const double w = 2 * kPi * std::clamp(f, 10.0, sr * 0.45) / sr;
    const double alpha = std::sin(w) / (2 * q);
    const double cw = std::cos(w);
    if (!high)
        set((1 - cw) / 2, 1 - cw, (1 - cw) / 2, 1 + alpha, -2 * cw, 1 - alpha);
    else
        set((1 + cw) / 2, -(1 + cw), (1 + cw) / 2, 1 + alpha, -2 * cw, 1 - alpha);
}

void Biquad::process(float* buf, int frames) {
    if (bypass) return;
    double x1 = l1_, x2 = l2_, y1 = r1_, y2 = r2_;
    for (int i = 0; i < frames; i++) {
        const double l = buf[i * 2];
        const double ol = b0_ * l + x1;
        x1 = b1_ * l - a1_ * ol + x2;
        x2 = b2_ * l - a2_ * ol;
        buf[i * 2] = static_cast<float>(ol);
        const double r = buf[i * 2 + 1];
        const double orr = b0_ * r + y1;
        y1 = b1_ * r - a1_ * orr + y2;
        y2 = b2_ * r - a2_ * orr;
        buf[i * 2 + 1] = static_cast<float>(orr);
    }
    // Keep tiny values from slowing the processor down (denormals).
    l1_ = std::fabs(x1) < 1e-25 ? 0.0 : x1;
    l2_ = std::fabs(x2) < 1e-25 ? 0.0 : x2;
    r1_ = std::fabs(y1) < 1e-25 ? 0.0 : y1;
    r2_ = std::fabs(y2) < 1e-25 ? 0.0 : y2;
}

// ----------------------------------------------------------------------------------------------------------- track

Track::Track() : chunks_(static_cast<size_t>(kMaxFrames / kChunk + 2)) {
    // Room for the waveform of the longest song at the finest step (64 frames).
    waveCap_ = static_cast<size_t>(kMaxFrames / 64 + 16);
    wave_ = std::make_unique<uint8_t[]>(waveCap_ * 3);
}

void Track::begin(int sampleRate, int64_t expectedMs) {
    rate_.store(sampleRate > 0 ? sampleRate : 44100, std::memory_order_release);
    const int r = rate();
    waveStep_ = std::max(r / 150, 64);
    const int64_t total = std::min<int64_t>(std::max<int64_t>(expectedMs, 1000) * r / 1000, kMaxFrames);
    total_.store(static_cast<int>(total), std::memory_order_release);
    // One-pole filters splitting bass (below ~250 Hz) and highs (above ~3 kHz) for the colours.
    aLow_ = static_cast<float>(1.0 - std::exp(-2.0 * kPi * 250.0 / r));
    aHigh_ = static_cast<float>(1.0 - std::exp(-2.0 * kPi * 3000.0 / r));
}

void Track::append(const float* stereo, int frames) {
    if (frames <= 0 || done()) return;
    int at = loaded();
    if (at + static_cast<int64_t>(frames) > kMaxFrames) {
        done_.store(true, std::memory_order_release);
        return;
    }
    int i = 0;
    while (i < frames) {
        const size_t c = static_cast<size_t>(at / kChunk);
        if (!chunks_[c]) chunks_[c] = std::make_unique<int16_t[]>(static_cast<size_t>(kChunk) * 2);
        int16_t* chunk = chunks_[c].get();
        const int off = at % kChunk;
        const int n = std::min(frames - i, kChunk - off);
        for (int k = 0; k < n; k++) {
            const float lf = stereo[(i + k) * 2], rf = stereo[(i + k) * 2 + 1];
            const int16_t l = static_cast<int16_t>(std::lround(clampf(lf, -1.f, 1.f) * 32767.f));
            const int16_t r = static_cast<int16_t>(std::lround(clampf(rf, -1.f, 1.f) * 32767.f));
            chunk[(off + k) * 2] = l;
            chunk[(off + k) * 2 + 1] = r;
            analyze((l + r) * (0.5f / 32768.f));
        }
        i += n;
        at += n;
        loaded_.store(at, std::memory_order_release);  // published after the samples are in
    }
    if (at > total()) total_.store(at, std::memory_order_release);
}

void Track::analyze(float x) {
    lowL_ += aLow_ * (x - lowL_);
    bandL_ += aHigh_ * (x - bandL_);
    const float low = lowL_;
    const float high = x - bandL_;
    const float mid = bandL_ - lowL_;
    pkLow_ = std::max(pkLow_, std::fabs(low));
    pkMid_ = std::max(pkMid_, std::fabs(mid));
    pkHigh_ = std::max(pkHigh_, std::fabs(high));
    sumSq_ += static_cast<double>(x) * x;
    sumN_++;
    if (++stepAt_ >= waveStep_) {
        const int s = waveSteps();
        if (static_cast<size_t>(s) < waveCap_) {
            const auto level = [](float v) {
                return static_cast<uint8_t>(std::clamp(static_cast<int>(std::sqrt(clampf(v, 0.f, 1.f)) * 255.f), 0, 255));
            };
            wave_[static_cast<size_t>(s) * 3] = level(pkLow_ * 1.4f);
            wave_[static_cast<size_t>(s) * 3 + 1] = level(pkMid_ * 1.8f);
            wave_[static_cast<size_t>(s) * 3 + 2] = level(pkHigh_ * 2.6f);
            waveSteps_.store(s + 1, std::memory_order_release);
        }
        stepAt_ = 0;
        pkLow_ = pkMid_ = pkHigh_ = 0;
    }
}

void Track::finish() {
    total_.store(loaded(), std::memory_order_release);
    if (sumN_ > 0) {
        const double rmsDb = 10.0 * std::log10(sumSq_ / static_cast<double>(sumN_) + 1e-12);
        // About -14 dB RMS for everything (loud modern masters come down, quiet old ones come up).
        autoGainDb_.store(clampf(static_cast<float>(-14.0 - rmsDb), -9.f, 9.f), std::memory_order_release);
    }
    done_.store(true, std::memory_order_release);
}

float Track::sample(int i, int c) const {
    if (i < 0 || i >= loaded()) return 0.f;
    const int16_t* chunk = chunks_[static_cast<size_t>(i / kChunk)].get();
    if (!chunk) return 0.f;
    return chunk[(i % kChunk) * 2 + c] * (1.f / 32768.f);
}

void Track::interp(double pos, float* out) const {
    const int i = static_cast<int>(std::floor(pos));
    const float f = static_cast<float>(pos - i);
    for (int c = 0; c < 2; c++) {
        const float y0 = sample(i - 1, c), y1 = sample(i, c), y2 = sample(i + 1, c), y3 = sample(i + 2, c);
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        out[c] = ((c3 * f + c2) * f + c1) * f + y1;
    }
}

void Track::setGrid(double periodMs, double phaseMs) {
    if (periodMs <= 0) return;
    const int r = rate();
    double p = periodMs * r / 1000.0;
    // Half-time and double-time readings folded into the usual range (63 → 126, 260 → 130).
    while (60.0 * r / p < 78.0) p /= 2;
    while (60.0 * r / p > 175.0) p *= 2;
    phase_.store(phaseMs * r / 1000.0, std::memory_order_release);
    period_.store(p, std::memory_order_release);
}

double Track::bpm() const {
    const double p = period();
    return p > 0 ? 60.0 * rate() / p : 0.0;
}

// ------------------------------------------------------------------------------------------------------------ deck

double Deck::beatFrac(double at) const {
    if (!track || track->period() <= 0) return -1;
    const double b = (at - track->phase()) / track->period();
    return b - std::floor(b);
}

double Deck::snap(double at, bool fl) const {
    if (!track || track->period() <= 0) return at;
    const double b = (at - track->phase()) / track->period();
    const double k = fl ? std::floor(b + 1e-6) : std::round(b);
    return track->phase() + k * track->period();
}

// ----------------------------------------------------------------------------------------------------------- mixer

Mixer::Mixer() : bufA_(kBlock * 2), bufB_(kBlock * 2) {}

int Mixer::outRate() const {
    std::lock_guard<std::mutex> g(lock_);
    return outRate_;
}

void Mixer::render(float* out, int frames, int outRate, float* cue) {
    std::lock_guard<std::mutex> g(lock_);
    outRate_ = outRate > 0 ? outRate : 48000;
    for (int at = 0; at < frames; at += kBlock) {
        const int n = std::min(kBlock, frames - at);
        renderBlock(out + static_cast<size_t>(at) * 2, n, cue ? cue + static_cast<size_t>(at) * 2 : nullptr);
    }
}

void Mixer::renderBlock(float* out, int n, float* cue) {
    if (glide_ != 0) {
        // The crossfader glides while an arrow key is held: 0.035 every 16 ms.
        crossfader_ = clampf(crossfader_ + glide_ * 0.035f * (static_cast<float>(n) / outRate_) / 0.016f, -1.f, 1.f);
        changed();
    }
    Deck& a = decks_[0];
    Deck& b = decks_[1];
    followSync(a, b);
    followSync(b, a);
    renderDeck(a, bufA_.data(), n);
    renderDeck(b, bufB_.data(), n);
    const auto [xa, xb] = xfade(crossfader_, sharpCurve_);
    const float ga = faderGain(a.fader) * xa;
    const float gb = faderGain(b.fader) * xb;
    const float m = master_;
    float pkL = 0, pkR = 0;
    for (int i = 0; i < n * 2; i++) {
        float v = (bufA_[i] * ga + bufB_[i] * gb) * m;
        // A gentle limiter: nothing past full scale, even with both decks loud.
        if (v > 0.9f)
            v = 0.9f + 0.1f * std::tanh((v - 0.9f) / 0.1f);
        else if (v < -0.9f)
            v = -0.9f - 0.1f * std::tanh((-v - 0.9f) / 0.1f);
        out[i] = v;
        if (i % 2 == 0)
            pkL = std::max(pkL, std::fabs(v));
        else
            pkR = std::max(pkR, std::fabs(v));
    }
    vuL_ = std::max(pkL, vuL_ * 0.94f);
    vuR_ = std::max(pkR, vuR_ * 0.94f);
    if (cue) {
        const bool anyCue = a.pfl || b.pfl;
        for (int i = 0; i < n * 2; i++) {
            const float sig = anyCue ? (a.pfl ? bufA_[i] : 0.f) + (b.pfl ? bufB_[i] : 0.f) : out[i];
            cue[i] = clampf((sig * (1.f - cueMix_) + out[i] * cueMix_) * phones_, -1.f, 1.f);
        }
    }
}

void Mixer::followSync(Deck& d, const Deck& other) {
    if (!d.sync) {
        d.phaseFix = 0;
        return;
    }
    if (!d.track || !other.track || d.track->period() <= 0 || other.track->period() <= 0) return;
    const auto want = ratioFor(d, other);
    if (!want) return;
    d.tempo = static_cast<float>((*want - 1.0) / d.range);
    // Phase: how far its beat is from the other's (in beats), pulled in gently.
    d.phaseFix = 0;
    if (d.playing && other.playing && !d.touching && d.nudge == 0 && !other.touching) {
        // Pulled in within a second or two (up to 4% faster or slower for a moment), left alone when it's on.
        const double diff = phaseDiff(d, other);
        d.phaseFix = std::fabs(diff) < 0.004 ? 0.0 : std::clamp(diff * 0.35, -0.04, 0.04);
    }
}

std::optional<double> Mixer::ratioFor(const Deck& d, const Deck& other) const {
    if (!d.track) return std::nullopt;
    const double mine = d.track->bpm();
    const double theirs = other.bpmNow();
    if (mine <= 0 || theirs <= 0) return std::nullopt;
    double r = theirs / mine;
    while (r > 1.5) r /= 2;
    while (r < 0.67) r *= 2;
    return r;
}

double Mixer::phaseDiff(const Deck& d, const Deck& other) const {
    const double a = d.beatFrac(d.pos);
    const double b = other.beatFrac(other.pos);
    if (a < 0 || b < 0) return 0;
    double x = b - a;
    if (x > 0.5) x -= 1.0;
    if (x < -0.5) x += 1.0;
    return x;
}

void Mixer::renderDeck(Deck& d, float* buf, int n) {
    const Track* t = d.track.get();
    const bool sounding = t && t->loaded() > 0 && d.sounding();
    if (!sounding) {
        std::fill(buf, buf + n * 2, 0.f);
        d.vu *= 0.9f;
        return;
    }
    // Speed: tempo, a held nudge (eased in and out), a nudge from the jog wheel, and the sync's phase pull.
    const double target = d.nudge * 0.04;
    d.nudgeNow += (target - d.nudgeNow) * 0.25;
    d.jogBend *= 0.85;
    const double speed = d.ratio() * (1.0 + d.nudgeNow + d.jogBend + d.phaseFix);
    const double step = speed * t->rate() / outRate_;
    if (d.touching || d.releasing > 0) {
        d.keylockOn = false;
        scratch(d, *t, buf, n, step);
    } else if (d.keylock && std::fabs(speed - 1.0) > 0.002) {
        keylocked(d, *t, buf, n, speed);
    } else {
        d.keylockOn = false;
        varispeed(d, *t, buf, n, step);
    }
    // The channel: gain, three-band EQ and the filter.
    const float gain = std::pow(10.f, (t->autoGainDb() + d.trim) / 20.f);
    const double sr = outRate_;
    d.lo.shelf(220.0, eqDb(d.eqLo), sr, false);
    d.mid.peak(1000.0, 0.7, eqDb(d.eqMid), sr);
    d.hi.shelf(3200.0, eqDb(d.eqHi), sr, true);
    const float f = d.filter;
    d.flt.pass(filterHz(f), 1.1, sr, f > 0, std::fabs(f) > 0.03f);
    for (int i = 0; i < n * 2; i++) buf[i] *= gain;
    d.lo.process(buf, n);
    d.mid.process(buf, n);
    d.hi.process(buf, n);
    d.flt.process(buf, n);
    float pk = 0;
    for (int i = 0; i < n * 2; i++) pk = std::max(pk, std::fabs(buf[i]));
    d.vu = std::max(pk, d.vu * 0.93f);
}

void Mixer::varispeed(Deck& d, const Track& t, float* buf, int n, double step) {
    double p = d.pos;
    const bool exact = step == 1.0 && p == std::floor(p);
    for (int k = 0; k < n; k++) {
        if (!advanceOk(d, t, p)) {
            std::fill(buf + k * 2, buf + n * 2, 0.f);
            p = d.pos;
            break;
        }
        if (exact) {
            buf[k * 2] = t.sample(static_cast<int>(p), 0);
            buf[k * 2 + 1] = t.sample(static_cast<int>(p), 1);
        } else {
            t.interp(p, buf + k * 2);
        }
        p += step;
        if (d.looping && d.loopOut > d.loopIn && p >= d.loopOut) p -= (d.loopOut - d.loopIn);
    }
    if (d.playing || d.cueHeld || d.hotHeld >= 0) d.pos = p;
}

bool Mixer::advanceOk(Deck& d, const Track& t, double p) {
    if (p < t.loaded() - 2) return true;
    if (t.done()) {
        d.playing = false;
        d.cueHeld = false;
        d.pos = t.loaded();
        changed();
    }
    return false;
}

void Mixer::keylocked(Deck& d, const Track& t, float* buf, int n, double speed) {
    if (d.tsRate != t.rate()) {
        d.ts.configure(t.rate());
        d.tsRate = t.rate();
        d.keylockOn = false;
    }
    if (!d.keylockOn) {
        d.ts.reset();
        d.fedPos = d.pos;
        d.kPos = d.pos;
        d.kFrames = 0;
        d.kFrac = 0;
        d.keylockOn = true;
    }
    d.ts.setTempo(speed);
    const double r = static_cast<double>(t.rate()) / outRate_;
    float* feed = d.feed.data();
    for (int k = 0; k < n; k++) {
        // Enough stretched sound for the next output frame (plus the interpolation's neighbours).
        while (d.kFrames < static_cast<int>(std::floor(d.kFrac)) + 4) {
            if (d.fedPos >= t.loaded() - 2) {
                if (t.done() && d.kFrames < 4) {
                    advanceOk(d, t, t.loaded());
                    std::fill(buf + k * 2, buf + n * 2, 0.f);
                    return;
                }
                if (!t.done()) {
                    std::fill(buf + k * 2, buf + n * 2, 0.f);
                    return;
                }
                break;
            }
            int m = 0;
            while (m < 1024 && d.fedPos < t.loaded()) {
                const int i = static_cast<int>(d.fedPos);
                feed[m * 2] = t.sample(i, 0);
                feed[m * 2 + 1] = t.sample(i, 1);
                m++;
                d.fedPos += 1.0;
                if (d.looping && d.loopOut > d.loopIn && d.fedPos >= d.loopOut) d.fedPos -= (d.loopOut - d.loopIn);
            }
            d.ts.push(feed, m);
            const int avail = d.ts.available();
            if (avail > 0) {
                if (static_cast<int>(d.kBuf.size()) < (d.kFrames + avail) * 2)
                    d.kBuf.resize(static_cast<size_t>(d.kFrames + avail) * 2 + 4096);
                d.kFrames += d.ts.pull(d.kBuf.data(), avail, d.kFrames);
            }
        }
        const int i = static_cast<int>(std::floor(d.kFrac));
        if (i + 2 >= d.kFrames) {
            // The very end of the song: nothing more to stretch.
            std::fill(buf + k * 2, buf + n * 2, 0.f);
            break;
        }
        if (r == 1.0) {
            buf[k * 2] = d.kBuf[static_cast<size_t>(i) * 2];
            buf[k * 2 + 1] = d.kBuf[static_cast<size_t>(i) * 2 + 1];
        } else {
            const float f = static_cast<float>(d.kFrac - i);
            for (int c = 0; c < 2; c++) {
                const float y0 = d.kBuf[static_cast<size_t>(std::max(i - 1, 0)) * 2 + c];
                const float y1 = d.kBuf[static_cast<size_t>(i) * 2 + c];
                const float y2 = d.kBuf[static_cast<size_t>(i + 1) * 2 + c];
                const float y3 = d.kBuf[static_cast<size_t>(i + 2) * 2 + c];
                const float c1 = 0.5f * (y2 - y0);
                const float c2 = y0 - 2.5f * y1 + 2.f * y2 - 0.5f * y3;
                const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
                buf[k * 2 + c] = ((c3 * f + c2) * f + c1) * f + y1;
            }
        }
        d.kFrac += r;
        // Drop what's been played from the front (keeping one frame for the interpolation).
        const int used = static_cast<int>(std::floor(d.kFrac)) - 1;
        if (used > 2048) {
            std::copy(d.kBuf.begin() + static_cast<long>(used) * 2, d.kBuf.begin() + static_cast<long>(d.kFrames) * 2,
                      d.kBuf.begin());
            d.kFrames -= used;
            d.kFrac -= used;
        }
    }
    // Where the song is: counted from the output (each output frame is speed of the song's frames). Time stretching
    // keeps time on average, so this stays on the beat, which sync depends on.
    double p = d.kPos + n * speed * t.rate() / outRate_;
    if (d.looping && d.loopOut > d.loopIn && p >= d.loopOut) p -= (d.loopOut - d.loopIn);
    d.kPos = p;
    d.pos = std::max(p, 0.0);
}

void Mixer::scratch(Deck& d, const Track& t, float* buf, int n, double step) {
    double p = d.pos;
    if (d.touching) {
        // Move toward where the hand put it within about 15 ms: smooth, but tight to the hand.
        const double want = (d.scratchTarget - p) / (outRate_ * 0.015);
        d.scratchVel += (std::clamp(want, -12.0, 12.0) - d.scratchVel) * 0.6;
    } else {
        // Let go: back up to speed (or down to a stop) over a few blocks.
        const double goal = d.playing ? step : 0.0;
        d.scratchVel += (goal - d.scratchVel) * 0.35;
        if (--d.releasing <= 0) {
            d.releasing = 0;
            d.scratchVel = goal;
        }
    }
    const double v = d.scratchVel;
    for (int k = 0; k < n; k++) {
        if (p < 0) p = 0;
        if (p >= t.loaded() - 2) {
            std::fill(buf + k * 2, buf + n * 2, 0.f);
            break;
        }
        t.interp(p, buf + k * 2);
        p += v;
    }
    if (std::fabs(v) < 0.02) std::fill(buf, buf + n * 2, 0.f);
    d.pos = std::clamp(p, 0.0, static_cast<double>(t.loaded()));
}

// ------------------------------------------------------------------------------------------------------ loading

bool Mixer::canLoad(int i, std::string* why) const {
    std::lock_guard<std::mutex> g(lock_);
    const Deck& d = decks_[i];
    const bool heard = d.fader > 0.05f && (i == 0 ? crossfader_ < 0.95f : crossfader_ > -0.95f);
    if (d.playing && heard) {
        if (why)
            *why = std::string("Deck ") + (i == 0 ? "A" : "B") +
                   " is playing: stop it (or pull its fader down) to load another song";
        return false;
    }
    return true;
}

void Mixer::load(int i, std::shared_ptr<Track> track) {
    std::lock_guard<std::mutex> g(lock_);
    Deck& d = decks_[i];
    d.track = std::move(track);
    d.playing = false;
    d.cueHeld = false;
    d.hotHeld = -1;
    d.touching = false;
    d.releasing = 0;
    d.pos = 0;
    d.cue = 0;
    d.hot.fill(-1);
    d.looping = false;
    d.loopIn = -1;
    d.loopOut = -1;
    d.sync = false;
    d.tempo = 0;
    d.keylockOn = false;
    d.lo.reset();
    d.mid.reset();
    d.hi.reset();
    d.flt.reset();
    cuesChanged_[i] = false;
    changed();
}

void Mixer::restoreCues(int i, const Track* track, double cue, const std::array<double, 8>& hot) {
    std::lock_guard<std::mutex> g(lock_);
    Deck& d = decks_[i];
    if (d.track.get() != track) return;
    d.cue = cue;
    if (d.pos == 0.0) d.pos = d.cue;
    d.hot = hot;
    changed();
}

std::shared_ptr<Track> Mixer::track(int i) const {
    std::lock_guard<std::mutex> g(lock_);
    return decks_[i].track;
}

// ---------------------------------------------------------------------------------------------------- transport

void Mixer::play(int i) {
    std::lock_guard<std::mutex> g(lock_);
    Deck& d = decks_[i];
    const Track* t = d.track.get();
    if (!t || t->loaded() == 0) return;
    if (d.playing) {
        d.playing = false;
    } else {
        if (d.pos >= t->loaded() - 2 && t->done()) d.pos = d.cue;
        // Starting a synced deck: on the other's beat.
        const Deck& other = decks_[1 - i];
        if (d.sync && other.playing) d.pos = std::max(d.pos + phaseDiff(d, other) * t->period(), 0.0);
        d.playing = true;
        d.cueHeld = false;
        d.hotHeld = -1;
    }
    d.keylockOn = false;
    changed();
}

void Mixer::cueDown(int i) {
    std::lock_guard<std::mutex> g(lock_);
    Deck& d = decks_[i];
    const Track* t = d.track.get();
    if (!t) return;
    if (d.playing) {
        d.playing = false;
        d.pos = d.cue;
    } else {
        if (std::fabs(d.pos - d.cue) > t->rate() * 0.01) {
            d.cue = quantize_ ? std::max(d.snap(d.pos), 0.0) : d.pos;
            d.pos = d.cue;
            cuesChanged_[i] = true;
        }
        d.cueHeld = true;
    }
    d.keylockOn = false;
    changed();
}

void Mixer::cueUp(int i) {
    std::lock_guard<std::mutex> g(lock_);
    Deck& d = decks_[i];
    if (!d.cueHeld) return;
    d.cueHeld = false;
    if (!d.playing) d.pos = d.cue;
    d.keylockOn = false;
    changed();
}

void Mixer::hotDown(int i, int n) {
    if (n < 0 || n > 7) return;
    std::lock_guard<std::mutex> g(lock_);
    Deck& d = decks_[i];
    const Track* t = d.track.get();
    if (!t) return;
    if (d.hot[n] < 0) {
        d.hot[n] = quantize_ && d.playing ? d.snap(d.pos) : d.pos;
        cuesChanged_[i] = true;
    } else if (d.playing) {
        // Keep the beat: land at the same point in the beat the deck was at.
        const double off = quantize_ && d.hasGrid() ? d.pos - d.snap(d.pos) : 0.0;
        d.pos = std::clamp(d.hot[n] + off, 0.0, static_cast<double>(t->loaded()));
        if (d.looping && (d.pos < d.loopIn || d.pos >= d.loopOut)) d.looping = false;
    } else {
        d.pos = d.hot[n];
        d.hotHeld = n;
    }
    d.keylockOn = false;
    changed();
}

void Mixer::hotUp(int i, int n) {
    std::lock_guard<std::mutex> g(lock_);
    Deck& d = decks_[i];
    if (d.hotHeld != n) return;
    d.hotHeld = -1;
    if (!d.playing) d.pos = d.hot[n];
    d.keylockOn = false;
    changed();
}

void Mixer::hotClear(int i, int n) {
    if (n < 0 || n > 7) return;
    std::lock_guard<std::mutex> g(lock_);
    decks_[i].hot[n] = -1;
    cuesChanged_[i] = true;
    changed();
}

void Mixer::seekTo(int i, double fraction) {
    std::lock_guard<std::mutex> g(lock_);
    Deck& d = decks_[i];
    const Track* t = d.track.get();
    if (!t) return;
    d.pos = std::clamp(fraction * t->total(), 0.0, std::max(0.0, t->loaded() - 1.0));
    d.keylockOn = false;
    changed();
}

void Mixer::beatJump(int i, double beats) {
    std::lock_guard<std::mutex> g(lock_);
    Deck& d = decks_[i];
    const Track* t = d.track.get();
    if (!t) return;
    const double by = t->period() > 0 ? beats * t->period() : beats * t->rate() * 0.5;
    d.pos = std::clamp(d.pos + by, 0.0, std::max(0.0, t->loaded() - 1.0));
    if (d.looping) {
        d.loopIn += by;
        d.loopOut += by;
    }
    d.keylockOn = false;
    changed();
}

// -------------------------------------------------------------------------------------------------------- loops

void Mixer::autoLoop(int i, double beats) {
    std::lock_guard<std::mutex> g(lock_);
    Deck& d = decks_[i];
    const Track* t = d.track.get();
    if (!t) return;
    if (d.looping) {
        d.looping = false;
        changed();
        return;
    }
    if (beats > 0) d.loopBeats = beats;
    const double len = t->period() > 0 ? d.loopBeats * t->period() : d.loopBeats * t->rate() * 0.5;
    // Quantized: starts on the beat (or, for loops shorter than a beat, on that fraction of the beat) just before.
    double start = d.pos;
    if (quantize_ && d.hasGrid()) {
        const double unit = std::min(t->period(), len);
        start = t->phase() + std::floor((d.pos - t->phase()) / unit) * unit;
    }
    d.loopIn = std::max(start, 0.0);
    d.loopOut = d.loopIn + len;
    d.looping = true;
    changed();
}

void Mixer::loopPad(int i, double beats) {
    bool same = false, on = false;
    {
        std::lock_guard<std::mutex> g(lock_);
        on = decks_[i].looping;
        same = on && decks_[i].loopBeats == beats;
    }
    if (same) {
        autoLoop(i);
        return;
    }
    if (on) autoLoop(i);
    autoLoop(i, beats);
}

void Mixer::loopHalve(int i) { resizeLoop(i, 0.5); }
void Mixer::loopDouble(int i) { resizeLoop(i, 2.0); }

void Mixer::resizeLoop(int i, double by) {
    std::lock_guard<std::mutex> g(lock_);
    Deck& d = decks_[i];
    const Track* t = d.track.get();
    if (!t) return;
    d.loopBeats = std::clamp(d.loopBeats * by, 1.0 / 32, 64.0);
    if (d.looping || d.loopIn >= 0) {
        const double len = t->period() > 0 ? d.loopBeats * t->period() : d.loopBeats * t->rate() * 0.5;
        d.loopOut = d.loopIn + len;
        if (d.looping && d.pos >= d.loopOut) d.pos = d.loopIn + std::fmod(d.pos - d.loopIn, len);
        d.keylockOn = false;
    }
    changed();
}

void Mixer::loopIn(int i) {
    std::lock_guard<std::mutex> g(lock_);
    Deck& d = decks_[i];
    if (!d.track) return;
    d.loopIn = quantize_ && d.hasGrid() ? d.snap(d.pos) : d.pos;
    if (d.loopOut <= d.loopIn) {
        d.loopOut = -1;
        d.looping = false;
    }
    changed();
}

void Mixer::loopOut(int i) {
    std::lock_guard<std::mutex> g(lock_);
    Deck& d = decks_[i];
    if (!d.track || d.loopIn < 0) return;
    const double at = quantize_ && d.hasGrid() ? d.snap(d.pos) : d.pos;
    if (at <= d.loopIn) return;
    d.loopOut = at;
    d.looping = true;
    if (d.hasGrid()) d.loopBeats = (d.loopOut - d.loopIn) / d.track->period();
    changed();
}

void Mixer::reloop(int i) {
    std::lock_guard<std::mutex> g(lock_);
    Deck& d = decks_[i];
    if (d.loopIn < 0 || d.loopOut <= d.loopIn) return;
    if (d.looping) {
        d.looping = false;
    } else {
        d.looping = true;
        if (d.pos >= d.loopOut || d.pos < d.loopIn) {
            d.pos = d.loopIn;
            d.keylockOn = false;
        }
    }
    changed();
}

void Mixer::setLoopBeats(double beats) {
    std::lock_guard<std::mutex> g(lock_);
    for (Deck& d : decks_) d.loopBeats = std::clamp(beats, 1.0 / 32, 64.0);
    changed();
}

// ------------------------------------------------------------------------------------- tempo, sync, nudge, jog

void Mixer::setTempo(int i, float v) {
    std::lock_guard<std::mutex> g(lock_);
    Deck& d = decks_[i];
    if (d.sync) return;
    d.tempo = clampf(v, -1.f, 1.f);
    changed();
}

void Mixer::tempoBy(int i, int steps) {
    float now;
    {
        std::lock_guard<std::mutex> g(lock_);
        now = decks_[i].tempo + steps * (0.001f / decks_[i].range);
    }
    setTempo(i, now);
}

void Mixer::cycleRange(int i) {
    std::lock_guard<std::mutex> g(lock_);
    Deck& d = decks_[i];
    const double ratio = d.ratio();
    d.range = d.range == 0.08f ? 0.16f : d.range == 0.16f ? 0.5f : 0.08f;
    d.tempo = clampf(static_cast<float>((ratio - 1.0) / d.range), -1.f, 1.f);
    changed();
}

void Mixer::toggleKeylock(int i) {
    std::lock_guard<std::mutex> g(lock_);
    decks_[i].keylock = !decks_[i].keylock;
    decks_[i].keylockOn = false;
    changed();
}

bool Mixer::toggleSync(int i, std::string* why) {
    std::lock_guard<std::mutex> g(lock_);
    Deck& d = decks_[i];
    Deck& other = decks_[1 - i];
    if (d.sync) {
        d.sync = false;
        changed();
        return true;
    }
    if (!d.hasGrid() || !other.hasGrid()) {
        if (why) *why = "Sync needs both songs' beats measured (still measuring?)";
        return false;
    }
    other.sync = false;
    const auto r = ratioFor(d, other);
    if (!r) return false;
    // A wider tempo range when the other song is far away in tempo.
    if (std::fabs(*r - 1.0) > d.range) d.range = std::fabs(*r - 1.0) <= 0.16 ? 0.16f : 0.5f;
    d.tempo = static_cast<float>((*r - 1.0) / d.range);
    d.sync = true;
    if (d.playing && other.playing) d.pos = std::max(d.pos + phaseDiff(d, other) * d.track->period(), 0.0);
    d.keylockOn = false;
    changed();
    return true;
}

void Mixer::nudge(int i, int dir) {
    std::lock_guard<std::mutex> g(lock_);
    decks_[i].nudge = std::clamp(dir, -1, 1);
}

void Mixer::jogTouch(int i, bool down) {
    std::lock_guard<std::mutex> g(lock_);
    Deck& d = decks_[i];
    if (!d.track) return;
    if (down) {
        d.touching = true;
        d.scratchTarget = d.pos;
        const int out = outRate_ > 0 ? outRate_ : 48000;
        d.scratchVel = d.playing ? d.ratio() * (static_cast<double>(d.track->rate()) / out) : 0.0;
        d.releasing = 0;
        d.keylockOn = false;
    } else if (d.touching) {
        d.touching = false;
        d.releasing = 12;
    }
    changed();
}

void Mixer::jog(int i, double revolutions) {
    std::lock_guard<std::mutex> g(lock_);
    Deck& d = decks_[i];
    const Track* t = d.track.get();
    if (!t) return;
    if (d.touching) {
        d.scratchTarget += revolutions * 1.8 * t->rate();
    } else if (d.playing) {
        d.jogBend = std::clamp(d.jogBend + revolutions * 1.2, -0.3, 0.3);
    } else {
        d.pos = std::clamp(d.pos + revolutions * 1.8 * t->rate() * 2, 0.0, std::max(0.0, t->loaded() - 1.0));
        d.keylockOn = false;
    }
}

// -------------------------------------------------------------------------------------------------- the mixer

void Mixer::setTrim(int i, float db) {
    std::lock_guard<std::mutex> g(lock_);
    decks_[i].trim = clampf(db, -12.f, 12.f);
    changed();
}

void Mixer::setEq(int i, int band, float v) {
    std::lock_guard<std::mutex> g(lock_);
    Deck& d = decks_[i];
    const float x = clampf(v, -1.f, 1.f);
    if (band == 0)
        d.eqLo = x;
    else if (band == 1)
        d.eqMid = x;
    else
        d.eqHi = x;
    changed();
}

void Mixer::killEq(int i, int band) {
    float now;
    {
        std::lock_guard<std::mutex> g(lock_);
        const Deck& d = decks_[i];
        now = band == 0 ? d.eqLo : band == 1 ? d.eqMid : d.eqHi;
    }
    setEq(i, band, now <= -0.98f ? 0.f : -1.f);
}

void Mixer::setFilter(int i, float v) {
    std::lock_guard<std::mutex> g(lock_);
    decks_[i].filter = clampf(v, -1.f, 1.f);
    changed();
}

void Mixer::setFader(int i, float v) {
    std::lock_guard<std::mutex> g(lock_);
    decks_[i].fader = clampf(v, 0.f, 1.f);
    changed();
}

bool Mixer::togglePfl(int i) {
    std::lock_guard<std::mutex> g(lock_);
    decks_[i].pfl = !decks_[i].pfl;
    changed();
    return decks_[i].pfl;
}

void Mixer::setCrossfader(float v) {
    std::lock_guard<std::mutex> g(lock_);
    crossfader_ = clampf(v, -1.f, 1.f);
    changed();
}

void Mixer::glideCrossfader(int dir) {
    std::lock_guard<std::mutex> g(lock_);
    glide_ = std::clamp(dir, -1, 1);
}

void Mixer::toggleCurve() {
    std::lock_guard<std::mutex> g(lock_);
    sharpCurve_ = !sharpCurve_;
    changed();
}

void Mixer::setMaster(float v) {
    std::lock_guard<std::mutex> g(lock_);
    master_ = clampf(v, 0.f, 1.f);
    changed();
}

void Mixer::setCueMix(float v) {
    std::lock_guard<std::mutex> g(lock_);
    cueMix_ = clampf(v, 0.f, 1.f);
    changed();
}

void Mixer::setPhones(float v) {
    std::lock_guard<std::mutex> g(lock_);
    phones_ = clampf(v, 0.f, 1.f);
    changed();
}

void Mixer::toggleQuantize() {
    std::lock_guard<std::mutex> g(lock_);
    quantize_ = !quantize_;
    changed();
}

bool Mixer::quantize() const {
    std::lock_guard<std::mutex> g(lock_);
    return quantize_;
}

void Mixer::stopAll() {
    std::lock_guard<std::mutex> g(lock_);
    for (Deck& d : decks_) {
        d.playing = false;
        d.cueHeld = false;
        d.hotHeld = -1;
        d.touching = false;
        d.releasing = 0;
        d.nudge = 0;
    }
    glide_ = 0;
    changed();
}

bool Mixer::anyPlaying() const {
    std::lock_guard<std::mutex> g(lock_);
    return decks_[0].playing || decks_[1].playing;
}

bool Mixer::anySounding() const {
    std::lock_guard<std::mutex> g(lock_);
    for (const Deck& d : decks_)
        if (d.track && d.sounding()) return true;
    return false;
}

bool Mixer::takeCuesChanged(int i) {
    std::lock_guard<std::mutex> g(lock_);
    const bool c = cuesChanged_[i];
    cuesChanged_[i] = false;
    return c;
}

std::pair<double, std::array<double, 8>> Mixer::cues(int i) const {
    std::lock_guard<std::mutex> g(lock_);
    return {decks_[i].cue, decks_[i].hot};
}

MixView Mixer::view() const {
    std::lock_guard<std::mutex> g(lock_);
    MixView v;
    for (int i = 0; i < 2; i++) {
        const Deck& d = decks_[i];
        DeckView& o = v.decks[i];
        const Track* t = d.track.get();
        o.loaded = t != nullptr;
        if (t) {
            o.rate = t->rate();
            o.total = t->total();
            o.loadedFrames = t->loaded();
            o.done = t->done();
            o.bpm = t->bpm();
            o.period = t->period();
            o.phase = t->phase();
            o.autoGainDb = t->autoGainDb();
            o.waveSteps = t->waveSteps();
            o.waveStep = t->waveStep();
        }
        o.pos = d.pos;
        o.playing = d.playing;
        o.cueHeld = d.cueHeld;
        o.hotHeld = d.hotHeld;
        o.keylock = d.keylock;
        o.sync = d.sync;
        o.looping = d.looping;
        o.pfl = d.pfl;
        o.touching = d.touching;
        o.tempo = d.tempo;
        o.range = d.range;
        o.ratio = d.ratio();
        o.bpmNow = d.bpmNow();
        o.cue = d.cue;
        o.hot = d.hot;
        o.loopIn = d.loopIn;
        o.loopOut = d.loopOut;
        o.loopBeats = d.loopBeats;
        o.trim = d.trim;
        o.eqHi = d.eqHi;
        o.eqMid = d.eqMid;
        o.eqLo = d.eqLo;
        o.filter = d.filter;
        o.fader = d.fader;
        o.vu = d.vu;
    }
    v.crossfader = crossfader_;
    v.master = master_;
    v.cueMix = cueMix_;
    v.phones = phones_;
    v.sharpCurve = sharpCurve_;
    v.quantize = quantize_;
    v.vuL = vuL_;
    v.vuR = vuR_;
    return v;
}

} // namespace sonica::deck
