// The DJ Deck's sound: what the knobs, faders and filters do, the song buffer and its waveform, the beat grid
// (counted the way DJs do, and measured when the analyzer hasn't), and the decks themselves: play, cue, hot cues,
// loops, sync, key lock and the crossfader. Sonicwave's DjDeckTest, and more.
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "sonica/deck.hpp"
#if defined(SONICA_HAS_OUTPUT)
#include <chrono>
#include <thread>

#include "sonica/player.hpp"
#endif

using namespace sonica::deck;

namespace {

int gFailures = 0;
void check(bool ok, const std::string& what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) gFailures++;
}
bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }

constexpr double kPi = 3.14159265358979323846;
constexpr double kSr = 44100.0;

/** Level (dB) of a sine at hz after f. */
double through(Biquad& f, double hz) {
    const int n = 44100;
    std::vector<float> buf(static_cast<size_t>(n) * 2);
    for (int i = 0; i < n * 2; i++) buf[i] = static_cast<float>(0.5 * std::sin(2 * kPi * hz * (i / 2) / kSr));
    f.process(buf.data(), n);
    float peak = 0;
    for (int i = n; i < n * 2; i++) peak = std::max(peak, std::fabs(buf[i]));  // after it has settled
    return 20 * std::log10(peak / 0.5);
}

/** A song of seconds: a tone at hz, with a click on every beat at bpm (none when 0). */
std::shared_ptr<Track> song(double seconds, double hz, double bpm, double amp = 0.3) {
    auto t = std::make_shared<Track>();
    const int rate = 44100;
    t->begin(rate, static_cast<int64_t>(seconds * 1000));
    const int n = static_cast<int>(seconds * rate);
    std::vector<float> s(static_cast<size_t>(n) * 2);
    const double beat = bpm > 0 ? 60.0 * rate / bpm : 0;
    for (int i = 0; i < n; i++) {
        double v = amp * std::sin(2 * kPi * hz * i / rate);
        if (beat > 0) {
            const double into = std::fmod(i, beat);
            if (into < rate * 0.03) v += 0.6 * std::exp(-into / (rate * 0.006)) * std::sin(2 * kPi * 60 * into / rate);
        }
        s[i * 2] = s[i * 2 + 1] = static_cast<float>(v);
    }
    t->append(s.data(), n);
    t->finish();
    return t;
}

/** The tone's frequency in out (left channel) from its upward zero crossings. */
double frequency(const std::vector<float>& s, int rate) {
    int crossings = 0;
    size_t first = 0, last = 0;
    for (size_t i = 1; i < s.size() / 2; i++)
        if (s[(i - 1) * 2] < 0 && s[i * 2] >= 0) {
            if (crossings == 0) first = i;
            last = i;
            crossings++;
        }
    return crossings > 1 ? (crossings - 1) * static_cast<double>(rate) / static_cast<double>(last - first) : 0;
}

std::vector<float> render(Mixer& m, double seconds, int rate = 44100) {
    std::vector<float> out(static_cast<size_t>(seconds * rate) * 2);
    m.render(out.data(), static_cast<int>(out.size() / 2), rate);
    return out;
}

double peakOf(const std::vector<float>& s) {
    float p = 0;
    for (float v : s) p = std::max(p, std::fabs(v));
    return p;
}

} // namespace

int main() {
    // ---- the knobs and faders
    check(near(eqDb(-1.f), -40, 0.01) && near(eqDb(0.f), 0, 0.01) && near(eqDb(1.f), 6, 0.01), "EQ knobs go from a kill to +6 dB");
    check(eqDb(-0.5f) > -15 && eqDb(-0.5f) < -5, "half way down the EQ is -5 to -15 dB");
    {
        Biquad lo;
        lo.shelf(220.0, eqDb(-1.f), kSr, false);
        const double bass = through(lo, 50.0);
        lo.reset();
        const double highs = through(lo, 6000.0);
        check(bass < -30 && highs > -1, "the low kill takes the bass and leaves the highs");
        Biquad hi;
        hi.shelf(3200.0, eqDb(-1.f), kSr, true);
        const double top = through(hi, 12000.0);
        hi.reset();
        check(top < -30 && through(hi, 60.0) > -1, "the high kill takes the highs and leaves the bass");
    }
    {
        check(near(filterHz(-1.f), 120, 1) && near(filterHz(1.f), 7000, 10), "the filter sweeps to 120 Hz and 7 kHz");
        Biquad lp, hp, off;
        lp.pass(filterHz(-1.f), 1.1, kSr, false, true);
        hp.pass(filterHz(1.f), 1.1, kSr, true, true);
        off.pass(1000.0, 1.1, kSr, false, false);
        check(through(lp, 5000.0) < -40 && through(hp, 100.0) < -40, "low-pass left, high-pass right");
        check(near(through(off, 5000.0), 0, 0.01), "in the middle the filter does nothing at all");
    }
    {
        const auto [a0, b0] = xfade(0.f, false);
        const auto [aL, bL] = xfade(-1.f, false);
        const auto [aR, bR] = xfade(1.f, false);
        check(near(a0, 1, 0.01) && near(b0, 1, 0.01), "both decks full with the crossfader in the middle");
        check(near(aL, 1, 0.01) && near(bL, 0, 0.01) && near(aR, 0, 0.01) && near(bR, 1, 0.01), "one deck at each end");
        const auto [sa, sb] = xfade(0.9f, true);
        check(near(sa, 1, 0.01) && near(sb, 1, 0.01) && near(xfade(1.f, true).first, 0, 0.01), "the sharp curve cuts only at the edge");
        check(near(faderGain(1.f), 1, 0.001) && near(faderGain(0.f), 0, 0.001) && faderGain(0.5f) > 0.2f && faderGain(0.5f) < 0.4f,
              "the channel fader: full at the top, silent at the bottom");
    }

    // ---- the song buffer
    {
        Track t;
        t.begin(44100, 2000);
        const int frames = 88200;
        std::vector<float> s(static_cast<size_t>(frames) * 2);
        for (int i = 0; i < frames; i++) s[i * 2] = s[i * 2 + 1] = static_cast<float>(2000.0 / 32767 * std::sin(2 * kPi * 440 * i / 44100.0));
        t.append(s.data(), frames);
        t.finish();
        check(t.loaded() == frames && t.done() && t.total() == frames, "the song buffer has every frame");
        check(t.waveSteps() > 200, "and a waveform (" + std::to_string(t.waveSteps()) + " steps)");
        float out[2];
        t.interp(1000.0, out);
        check(near(out[0], t.sample(1000, 0), 1e-6), "exact at whole frames");
        t.interp(1000.5, out);
        check(std::fabs(out[0] - (t.sample(1000, 0) + t.sample(1001, 0)) / 2) < 0.01f, "smooth between them");
        check(near(t.autoGainDb(), 9, 0.01), "a quiet song (-27 dB) is turned up, by at most 9 dB");
    }
    {
        Track t;
        t.begin(44100, 1000);
        t.setGrid(60000.0 / 63, 120.0);
        check(near(t.bpm(), 126, 0.01), "a beat grid measured at half time counts double (63 → 126)");
        t.setGrid(60000.0 / 260, 0.0);
        check(near(t.bpm(), 130, 0.01) && near(t.phase(), 0, 0.01), "and at double time half (260 → 130)");
    }
    {
        auto t = song(70, 220, 125);
        const auto m = measure(*t);
        check(m && near(60000.0 / m->periodMs, 125, 0.6), "a song's tempo is measured when the analyzer has none (" +
                                                              std::to_string(m ? 60000.0 / m->periodMs : 0) + ")");
        if (m) {
            const double beat = m->periodMs;
            const double off = std::fmod(m->phaseMs, beat);
            check(off < 15 || beat - off < 15, "and the grid lands on the beats");
        }
    }

    // ---- the decks
    {
        Mixer m;
        auto a = song(30, 440, 120);
        a->setGrid(500, 0);
        m.load(0, a);
        render(m, 0.1);
        check(m.view().decks[0].pos == 0, "a loaded deck waits for play");
        m.play(0);
        render(m, 1.0);
        check(near(m.view().decks[0].pos, 44100, 1), "playing moves on at the song's own speed");
        m.play(0);
        m.seekTo(0, 0.5);
        // Stopped: CUE sets the cue point (on the beat with quantize) and plays while held.
        m.cueDown(0);
        const double cue = m.view().decks[0].cue;
        check(near(std::fmod(cue, 22050.0), 0, 1) && near(cue, 15 * 44100.0, 22050), "CUE stopped sets the cue on a beat");
        render(m, 0.5);
        check(m.view().decks[0].pos > cue + 20000, "and plays while held");
        m.cueUp(0);
        check(m.view().decks[0].pos == cue, "letting go goes back to it");
        check(m.takeCuesChanged(0) && !m.takeCuesChanged(0), "the new cue point is to be kept with the song");
        // Hot cues: an empty pad sets one, a set pad jumps there.
        m.hotDown(0, 2);
        m.hotUp(0, 2);
        check(m.view().decks[0].hot[2] == cue, "an empty hot cue is set where the deck is");
        m.seekTo(0, 0.1);
        m.play(0);
        m.hotDown(0, 2);
        check(near(m.view().decks[0].pos, cue, 1), "a set hot cue jumps there, keeping the beat");
        // A 4-beat loop keeps the deck inside two seconds.
        m.autoLoop(0);
        const auto v = m.view().decks[0];
        check(v.looping && near(v.loopOut - v.loopIn, 4 * 22050, 1), "a 4-beat loop is 4 beats long");
        render(m, 5.0);
        const double pos = m.view().decks[0].pos;
        check(pos >= v.loopIn && pos < v.loopOut, "and the deck stays in it");
        m.loopHalve(0);
        check(near(m.view().decks[0].loopOut - m.view().decks[0].loopIn, 2 * 22050, 1), "loop ½ halves it");
        m.autoLoop(0);
        check(!m.view().decks[0].looping, "pressed again, the loop ends");
        const double before = m.view().decks[0].pos;
        m.beatJump(0, 4);
        check(near(m.view().decks[0].pos, before + 2 * 44100, 2), "beat jump moves 4 beats");
    }
    {
        // Sync: deck B (125 BPM) takes deck A's tempo (120) and its beat.
        Mixer m;
        auto a = song(60, 440, 120);
        auto b = song(60, 330, 125);
        a->setGrid(500, 0);
        b->setGrid(480, 0);
        m.load(0, a);
        m.load(1, b);
        std::string why;
        m.play(0);
        m.seekTo(1, 0.2);
        m.beatJump(1, 0.3);
        m.play(1);
        check(m.toggleSync(1, &why), "sync on");
        check(near(m.view().decks[1].bpmNow, 120, 0.01), "the synced deck plays at the other's tempo");
        render(m, 6.0);
        const auto va = m.view().decks[0], vb = m.view().decks[1];
        double diff = std::fmod(vb.pos / vb.period - va.pos / va.period + 10.5, 1.0) - 0.5;
        check(std::fabs(diff) < 0.02, "and its beats land on the other's (" + std::to_string(diff) + " beats off)");
        m.setTempo(1, 0.5f);
        check(near(m.view().decks[1].bpmNow, 120, 0.01), "a synced deck's tempo fader does nothing");
        Mixer n;
        auto c = song(10, 440, 0);
        n.load(0, c);
        n.load(1, b);
        check(!n.toggleSync(1, &why) && why.find("beats measured") != std::string::npos, "sync needs both songs' beats");
    }
    {
        // Key lock: faster without a higher pitch; off, the pitch follows the tempo like a turntable.
        Mixer m;
        auto a = song(20, 441, 0, 0.5);
        m.load(0, a);
        m.setTempo(0, 1.f);  // +8%
        m.play(0);
        render(m, 0.5);
        const double locked = frequency(render(m, 2.0), 44100);
        m.toggleKeylock(0);
        render(m, 0.2);
        const double turntable = frequency(render(m, 2.0), 44100);
        check(near(locked, 441, 5), "key lock keeps the pitch at +8% (" + std::to_string(locked) + " Hz)");
        check(near(turntable, 441 * 1.08, 5), "without it the pitch rises 8% (" + std::to_string(turntable) + " Hz)");
        check(near(m.view().decks[0].bpmNow, 0, 0.01), "a song without a grid has no BPM");
    }
    {
        // The crossfader and the faders.
        Mixer m;
        m.load(0, song(10, 440, 0));
        m.load(1, song(10, 440, 0));
        m.play(1);
        m.setCrossfader(-1);
        check(peakOf(render(m, 0.3)) < 1e-4, "the crossfader all the way to A silences B");
        m.setCrossfader(0);
        check(peakOf(render(m, 0.3)) > 0.05, "in the middle B is heard");
        m.setFader(1, 0);
        check(peakOf(render(m, 0.3)) < 1e-4, "its fader down silences it");
        std::string why;
        m.setFader(1, 1);
        check(!m.canLoad(1, &why) && why.find("Deck B is playing") == 0, "a playing deck that's heard isn't replaced");
        m.setFader(1, 0);
        check(m.canLoad(1, &why), "with its fader down it is");
        // Headphones: the deck with CUE on, at full cue/master mix to the left.
        m.setFader(1, 0);
        m.setCueMix(0);
        m.togglePfl(1);
        std::vector<float> out(4410 * 2), cue(4410 * 2);
        m.render(out.data(), 4410, 44100, cue.data());
        check(peakOf(out) < 1e-4 && peakOf(cue) > 0.05, "CUE sends a deck to the headphones before the crowd hears it");
        m.stopAll();
        check(!m.anySounding(), "stopping everything stops both decks");
    }
    {
        // The jog wheel touched scratches: the song follows the hand, backwards too.
        Mixer m;
        m.load(0, song(10, 440, 0));
        m.seekTo(0, 0.5);
        render(m, 0.05);
        const double at = m.view().decks[0].pos;
        m.jogTouch(0, true);
        m.jog(0, -0.5);  // half a turn back: 0.9 s
        render(m, 0.3);
        check(near(m.view().decks[0].pos, at - 0.9 * 44100, 2000), "scratching back half a turn goes back 0.9 s");
        m.jogTouch(0, false);
        render(m, 0.3);
        check(!m.anySounding(), "let go on a stopped deck, it stays stopped");
    }

#if defined(SONICA_HAS_OUTPUT)
    {
        // The music player hands its output to the deck, and takes it back.
        sonica::Player::Config c;
        c.manual = true;
        c.manualRate = 48000;
        sonica::Player p(c);
        p.setExternal([](float* out, int frames, int) {
            for (int i = 0; i < frames * 2; i++) out[i] = 0.25f;
        });
        std::vector<float> got(4096 * 2);
        int n = 0;
        for (int tries = 0; tries < 200 && n == 0; tries++) {
            n = p.pull(got.data(), 4096);
            if (n == 0) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        check(n > 0 && near(got[0], 0.25f, 1e-6) && p.outputRate() == 48000, "the player plays an external source through its output");
        p.setExternal(nullptr);
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        check(p.pull(got.data(), 4096) == 0, "and stops when it's given back");
    }
#endif

    std::printf("%s\n", gFailures == 0 ? "All passed" : "FAILED");
    return gFailures == 0 ? 0 : 1;
}
