// The player: writes small WAV files and plays them through the player with no sound card (pull() takes the
// sound), checking that album tracks join without losing or adding a sample, that crossfades and blends start and
// end where planned (a beat-matched one with the new song's beats on the old one's), that Automix orders songs by
// tempo, that seeking, pausing, the volume and broken songs behave, and that a song read through a
// ByteReader decodes to exactly the same samples as the file. One last check plays through miniaudio's null
// device, in real time.
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "sonica/automix.hpp"
#include "sonica/decoder.hpp"
#include "sonica/player.hpp"

using namespace sonica;

namespace {

int gFailures = 0;

void check(bool ok, const std::string& what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) gFailures++;
}

void put32(std::ofstream& o, uint32_t v) { o.write(reinterpret_cast<const char*>(&v), 4); }
void put16(std::ofstream& o, uint16_t v) { o.write(reinterpret_cast<const char*>(&v), 2); }

/** A stereo signal well under full scale (so the limiter never touches it), different in each channel. */
std::vector<int16_t> makeSignal(int frames, uint32_t seed) {
    std::vector<int16_t> s(static_cast<size_t>(frames) * 2);
    uint32_t x = seed;
    for (int f = 0; f < frames; f++)
        for (int c = 0; c < 2; c++) {
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            const double tone = 9000.0 * std::sin(f * (0.013 + 0.004 * c));
            s[static_cast<size_t>(f) * 2 + c] = static_cast<int16_t>(tone + static_cast<int>(x % 2001) - 1000);
        }
    return s;
}

std::string writeWav(const std::string& name, const int16_t* s, int frames, int rate) {
    const auto path = (std::filesystem::temp_directory_path() / name).string();
    std::ofstream o(path, std::ios::binary);
    const uint32_t bytes = static_cast<uint32_t>(frames) * 4;
    o.write("RIFF", 4);
    put32(o, 36 + bytes);
    o.write("WAVE", 4);
    o.write("fmt ", 4);
    put32(o, 16);
    put16(o, 1);
    put16(o, 2);
    put32(o, static_cast<uint32_t>(rate));
    put32(o, static_cast<uint32_t>(rate * 4));
    put16(o, 4);
    put16(o, 16);
    o.write("data", 4);
    put32(o, bytes);
    o.write(reinterpret_cast<const char*>(s), bytes);
    return path;
}

PlayerItem fileItem(const std::string& key, const std::string& path, int64_t durationMs = 0) {
    PlayerItem item;
    item.key = key;
    item.durationMs = durationMs;
    item.open = [path](int64_t startMs, std::string* error) {
        Decoder::Options o;
        o.startMs = startMs;
        return Decoder::open(path, o, error);
    };
    return item;
}

/** What the listener heard, in order. */
struct Events {
    std::mutex m;
    std::vector<PlayerEvent> list;
    void add(const PlayerEvent& e) {
        std::lock_guard<std::mutex> g(m);
        list.push_back(e);
    }
    bool ended() {
        std::lock_guard<std::mutex> g(m);
        for (const auto& e : list)
            if (e.type == PlayerEvent::Type::Ended) return true;
        return false;
    }
    std::string summary() {
        std::lock_guard<std::mutex> g(m);
        std::string s;
        for (const auto& e : list) {
            if (!s.empty()) s += ' ';
            s += e.type == PlayerEvent::Type::Advanced ? "advanced:" + e.key
               : e.type == PlayerEvent::Type::Ended    ? std::string("ended")
                                                       : "error:" + e.key;
        }
        return s;
    }
};

/** Pulls everything until the player says it ended (or 20 seconds pass). */
std::vector<float> pullAll(Player& p, Events& ev, size_t stopAfter = SIZE_MAX) {
    std::vector<float> out;
    std::vector<float> buf(1024 * 2);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (std::chrono::steady_clock::now() < deadline && out.size() / 2 < stopAfter) {
        const int want = static_cast<int>(std::min<size_t>(1024, stopAfter - out.size() / 2));
        const int n = p.pull(buf.data(), want);
        out.insert(out.end(), buf.begin(), buf.begin() + n * 2);
        if (n == 0) {
            if (ev.ended()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    return out;
}

Player::Config manual(int rate = 0) {
    Player::Config c;
    c.manual = true;
    c.manualRate = rate;
    return c;
}

/** A ByteReader over bytes in memory, counting its reads. */
class MemoryReader : public ByteReader {
public:
    explicit MemoryReader(std::vector<uint8_t> data) : data_(std::move(data)) {}
    int64_t read(uint8_t* buf, int n) override {
        reads++;
        const int64_t left = static_cast<int64_t>(data_.size()) - pos_;
        const int64_t k = std::min<int64_t>(n, left);
        if (k <= 0) return 0;
        std::memcpy(buf, data_.data() + pos_, static_cast<size_t>(k));
        pos_ += k;
        return k;
    }
    bool seek(int64_t offset) override {
        if (offset < 0 || offset > static_cast<int64_t>(data_.size())) return false;
        pos_ = offset;
        return true;
    }
    int64_t size() const override { return static_cast<int64_t>(data_.size()); }
    int reads = 0;

private:
    std::vector<uint8_t> data_;
    int64_t pos_ = 0;
};

std::vector<uint8_t> readFile(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

void testByteReader(const std::string& path) {
    std::string err;
    auto fromFile = Decoder::open(path, {}, &err);
    auto reader = std::make_unique<MemoryReader>(readFile(path));
    MemoryReader* r = reader.get();
    auto fromReader = Decoder::open(std::move(reader), {}, &err);
    check(fromFile && fromReader, "a song opens through a ByteReader " + err);
    if (!fromFile || !fromReader) return;
    check(fromReader->rate() == 44100 && fromReader->channels() == 2, "  its rate and channels");
    std::vector<float> a, b;
    while (fromFile->read(a) > 0) {}
    while (fromReader->read(b) > 0) {}
    check(!a.empty() && a == b, "  every sample matches the file's");
    check(r->reads > 0, "  the reads went through the reader");
    // Sample-exact seeking works the same through it.
    fromFile->seek(700);
    fromReader->seek(700);
    a.clear();
    b.clear();
    fromFile->read(a);
    fromReader->read(b);
    check(!a.empty() && a == b, "  a seek lands on the same sample");

    auto broken = Decoder::open(std::make_unique<MemoryReader>(std::vector<uint8_t>(5000, 7)), {}, &err);
    check(!broken && !err.empty(), "  bytes that aren't a song fail with a reason");
    check(!Decoder::open(std::unique_ptr<ByteReader>(), {}, &err), "  no reader fails");
}

void testGapless(const std::vector<int16_t>& sig, const std::string& a, const std::string& b, const std::string& c,
                 int framesA, int framesB) {
    Player p(manual());
    Events ev;
    p.setListener([&](const PlayerEvent& e) {
        ev.add(e);
        // The app answers each change with the song after it.
        if (e.type == PlayerEvent::Type::Advanced && e.key == "b") p.setNext(fileItem("c", c));
    });
    p.play(fileItem("a", a), 0);
    p.setNext(fileItem("b", b));
    const std::vector<float> out = pullAll(p, ev);
    const size_t total = sig.size() / 2;
    check(out.size() / 2 == total, "gapless: every frame of three songs, nothing added (" +
                                       std::to_string(out.size() / 2) + " of " + std::to_string(total) + ")");
    bool same = out.size() == sig.size();
    size_t firstBad = 0;
    for (size_t i = 0; same && i < sig.size(); i++)
        if (out[i] != static_cast<float>(sig[i]) / 32768.f) {
            same = false;
            firstBad = i / 2;
        }
    check(same, "  every sample exactly the original" + (same ? std::string() : " (first wrong frame " + std::to_string(firstBad) + ", songs join at " + std::to_string(framesA) + " and " + std::to_string(framesA + framesB) + ")"));
    check(ev.summary() == "advanced:b advanced:c ended", "  the events: " + ev.summary());
    check(!p.isPlaying(), "  stopped at the end");
}

void testRates(const std::string& a44, const std::string& b48) {
    // Played at 48 kHz: the 44.1 kHz song goes through the resampler, the 48 kHz one straight through.
    Player p(manual(48000));
    Events ev;
    p.setListener([&](const PlayerEvent& e) { ev.add(e); });
    p.play(fileItem("a", a44), 0);
    p.setNext(fileItem("b", b48));
    const std::vector<float> out = pullAll(p, ev);
    const double secs = out.size() / 2 / 48000.0;
    check(std::fabs(secs - 2.0) < 0.02, "rates: a 44.1 kHz and a 48 kHz second at 48 kHz make two seconds (" + std::to_string(secs) + ")");
    check(ev.summary() == "advanced:b ended", "  the events: " + ev.summary());
    check(p.outputRate() == 48000, "  the output stayed at 48 kHz");
}

void testCrossfade(const std::string& longSong, const std::string& next) {
    // 8 s then 3 s at 16 kHz with a 1-second crossfade: the blend starts at 7 s, so 10 s in all.
    automix::Options o;
    o.crossfadeSec = 1;
    automix::StylePicker picker;
    auto plan = automix::plan(o, std::nullopt, std::nullopt, 0, 8000, false, false, picker, 3000);
    check(plan && plan->switchAt == 7000 && plan->fadeMs == 1000 && plan->style == "blend" && !plan->automix,
          "crossfade: planned at 7 s for 1 s");
    if (!plan) return;
    Player p(manual());
    Events ev;
    p.setListener([&](const PlayerEvent& e) { ev.add(e); });
    p.play(fileItem("long", longSong), 0);
    p.setNext(fileItem("next", next), plan);
    std::vector<float> out = pullAll(p, ev, 16000 * 7 + 8000);  // half way through the blend
    PlayerStatus s = p.status();
    check(s.blend.has_value() && s.blend->fromKey == "long" && s.blend->toKey == "next",
          "  the blend shows while it plays");
    std::vector<float> rest = pullAll(p, ev);
    const double secs = (out.size() + rest.size()) / 2 / 16000.0;
    check(std::fabs(secs - 10.0) < 0.05, "  10 seconds in all (" + std::to_string(secs) + ")");
    check(ev.summary() == "advanced:next ended", "  the events: " + ev.summary());
    check(!p.status().blend.has_value(), "  the blend is over");
}

void testAutomixPlans() {
    automix::StylePicker picker;
    automix::Options o;
    check(!automix::plan(o, std::nullopt, std::nullopt, 0, 200000, false, false, picker), "plans: off means gapless");
    o.crossfadeSec = 5;
    check(!automix::plan(o, std::nullopt, std::nullopt, 0, 200000, true, false, picker), "  albums stay seamless");
    o.crossfadeSameAlbum = true;
    check(automix::plan(o, std::nullopt, std::nullopt, 0, 200000, true, false, picker).has_value(), "  unless asked");
    check(!automix::plan(o, std::nullopt, std::nullopt, 196000, 200000, false, false, picker), "  too late to crossfade");
    check(!automix::plan(o, std::nullopt, std::nullopt, 0, 200000, false, true, picker), "  spoken word never blends");
    o.automix = true;
    o.crossfadeSec = 0;
    auto fitted = automix::plan(o, std::nullopt, std::nullopt, 0, 9000, false, false, picker, 0);
    check(fitted && fitted->fadeMs == 3000 && fitted->switchAt == 6000, "  Automix fits the blend to a short song");
    // Beat-matched: 120 BPM into 122 BPM, 16 beats.
    automix::Beat a{500.f, 120.f, 0.8f}, b{491.8f, 40.f, 0.8f};
    auto beat = automix::plan(o, a, b, 0, 240000, false, false, picker, 200000);
    check(beat && beat->beatMatched() && beat->fadeMs == 8000 && (beat->switchAt - 120) % 2000 == 0 &&
              beat->switchAt <= 240000 - 8000 - 1500 && beat->nextStart == 40,
          "  beat-matched on the bar");
    automix::Mix m;
    automix::mixAt("blend", 0.5f, m);
    check(std::fabs(m.inVol - 0.70710678f) < 1e-6f && std::fabs(m.outVol - 0.70710678f) < 1e-6f, "  equal power half way");
    automix::mixAt("bassswap", 0.55f, m);
    check(m.inLowCut == 0.f && m.outLowCut == 1.f, "  the basses swap");
    check(automix::bestStyle(0.9f, 0.3f, true) == "filter" && automix::bestStyle(0.2f, 0.2f, false) == "blend",
          "  styles from energy");
}

void testAutomixOrder() {
    std::mt19937 rnd(1);
    const std::map<std::string, double> set = {{"a", 120}, {"b", 150}, {"c", 124}, {"d", 128}, {"e", 146}};
    std::vector<std::string> keys;
    for (const auto& [k, v] : set) keys.push_back(k);
    const auto bpmOf = [](const std::map<std::string, double>& m) {
        return [&m](const std::string& k) -> std::optional<double> {
            const auto it = m.find(k);
            return it == m.end() || it->second <= 0 ? std::nullopt : std::optional<double>(it->second);
        };
    };
    const auto chained = automix::order(keys, bpmOf(set), std::string("a"), rnd);
    check(chained == std::vector<std::string>{"a", "c", "d", "e", "b"}, "order: a set is chained by tempo");

    // A whole library steps through close tempos, the unmeasured song last.
    std::map<std::string, double> lib;
    std::mt19937 r(7);
    std::uniform_real_distribution<double> tempo(85.0, 169.0);
    for (int i = 0; i < 2000; i++) lib["s" + std::to_string(i)] = tempo(r);
    lib["x"] = 0;
    std::vector<std::string> all;
    for (const auto& [k, v] : lib) all.push_back(k);
    std::mt19937 r3(3);
    const auto o = automix::order(all, bpmOf(lib), std::string("s0"), r3);
    int jumps = 0;
    for (size_t i = 1; i + 1 < o.size(); i++)
        if (automix::distance(lib[o[i - 1]], lib[o[i]]) > 0.085) jumps++;
    check(o.size() == all.size() && o.front() == "s0" && o.back() == "x" && jumps <= 2,
          "  a library goes through neighbouring tempo bins (" + std::to_string(jumps) + " big jumps)");
    check(std::fabs(automix::djBpm(60000.f / 63) - 126) < 0.01 && std::fabs(automix::djBpm(60000.f / 260) - 130) < 0.01,
          "  tempos counted the way DJs do");
    check(automix::styleName("bassswap") == "Bass swap" && automix::styleName("??") == "Smooth blend" &&
              !automix::styleHelp("mix").empty(),
          "  the styles' names and help");
}

/** Short clicks on one side only (left or right), one every period ms from phase ms. */
std::vector<int16_t> clicks(int rate, int ms, float phase, float period, bool left) {
    std::vector<int16_t> s(static_cast<size_t>(rate) * ms / 1000 * 2, 0);
    for (double t = phase; t < ms; t += period) {
        const int at = static_cast<int>(std::lround(t * rate / 1000));
        for (int i = 0; i < rate / 200 && at + i < static_cast<int>(s.size() / 2); i++) {
            const double v = 0.6 * std::sin(2 * 3.14159265358979 * 1000.0 * i / rate) * (1.0 - static_cast<double>(i) * 200 / rate);
            s[static_cast<size_t>(at + i) * 2 + (left ? 0 : 1)] = static_cast<int16_t>(v * 32767);
        }
    }
    return s;
}

/** Where the clicks start on one side (frame numbers): above a small level after 50 ms of quiet. */
std::vector<int64_t> onsets(const std::vector<float>& out, int rate, int channel) {
    std::vector<int64_t> at;
    int64_t quiet = rate;
    for (size_t f = 0; f < out.size() / 2; f++) {
        if (std::fabs(out[f * 2 + static_cast<size_t>(channel)]) > 0.02f) {
            if (quiet >= rate / 20) at.push_back(static_cast<int64_t>(f));
            quiet = 0;
        } else {
            quiet++;
        }
    }
    return at;
}

void testBeatMatchedStart() {
    // Two 120 BPM songs at 16 kHz, the old one's clicks on the left, the new one's on the right. The switch (30.017 s,
    // on the old song's bar) falls just after one of the mixer's 32 ms blocks, so the blend starts 31 ms late: the
    // new song must start as far into its beat, so every click of the two lands together.
    const int rate = 16000;
    const auto a = clicks(rate, 40000, 17, 500, true);
    const auto b = clicks(rate, 40000, 260, 500, false);
    const std::string pa = writeWav("sonica_player_beat_a.wav", a.data(), static_cast<int>(a.size() / 2), rate);
    const std::string pb = writeWav("sonica_player_beat_b.wav", b.data(), static_cast<int>(b.size() / 2), rate);
    automix::Options o;
    o.automix = true;
    o.style = "blend";
    automix::StylePicker picker;
    const auto plan = automix::plan(o, automix::Beat{500.f, 17.f, 0.5f}, automix::Beat{500.f, 260.f, 0.5f}, 0, 40000, false,
                                    false, picker, 40000);
    check(plan && plan->beatMatched() && plan->switchAt == 30017 && plan->nextStart == 260 && plan->fadeMs == 8000,
          "beat-matched start: planned on the bar at 30.017 s");
    if (!plan) return;
    Player p(manual());
    Events ev;
    p.setListener([&](const PlayerEvent& e) { ev.add(e); });
    p.play(fileItem("a", pa), 0);
    p.setNext(fileItem("b", pb), plan);
    std::vector<float> out = pullAll(p, ev, static_cast<size_t>(rate) * 34);
    const PlayerStatus s = p.status();
    check(s.blend && s.blend->beatMatched && s.blend->automix && s.blend->beatMs == 500.f && s.blend->ratio == 1.f,
          "  the blend says it's beat-matched, at the old song's beat");
    std::vector<float> rest = pullAll(p, ev, static_cast<size_t>(rate) * 4);
    out.insert(out.end(), rest.begin(), rest.end());
    const auto left = onsets(out, rate, 0), right = onsets(out, rate, 1);
    int64_t worst = 0;
    int seen = 0;
    for (int64_t r : right) {
        if (r < rate * 306 / 10 || r > rate * 37) continue;
        int64_t nearest = INT64_MAX;
        for (int64_t l : left) nearest = std::min<int64_t>(nearest, std::llabs(l - r));
        worst = std::max(worst, nearest);
        seen++;
    }
    check(seen >= 10 && worst <= 2, "  the two songs' beats land together (" + std::to_string(seen) + " beats, " +
                                        std::to_string(worst) + " frames apart at most)");
    for (const auto& f : {pa, pb}) {
        std::error_code ec;
        std::filesystem::remove(f, ec);
    }
}

void testSeekPauseVolume(const std::string& path) {
    Player p(manual());
    Events ev;
    p.setListener([&](const PlayerEvent& e) { ev.add(e); });
    p.play(fileItem("a", path), 0);
    pullAll(p, ev, 4410);
    p.seek(1000);
    std::vector<float> after = pullAll(p, ev, 4410);
    const int64_t pos = p.positionMs();
    check(pos >= 1000 && pos <= 1150, "seek: the position follows the sound (" + std::to_string(pos) + " ms)");
    // The first frames after the seek are the file's frames from 1 s on.
    std::string err;
    auto d = Decoder::open(path, {}, &err);
    std::vector<float> all;
    while (d && d->read(all) > 0) {}
    bool same = after.size() == 4410 * 2 && all.size() >= (44100 + 4410) * 2;
    for (size_t i = 0; same && i < after.size(); i++) same = after[i] == all[44100 * 2 + i];
    check(same, "  lands on the exact sample");

    p.pause();
    check(!p.isPlaying() && !p.status().playing, "pause: stops");
    p.resume();
    check(p.isPlaying(), "  and plays on");

    p.setVolume(0.f);
    std::vector<float> quiet = pullAll(p, ev, 44100 / 2);
    float tail = 0;
    for (size_t i = quiet.size() / 2; i < quiet.size(); i++) tail = std::max(tail, std::fabs(quiet[i]));
    check(tail == 0.f, "volume: glides to silence");
    p.stop();
    check(!p.isPlaying() && p.status().key.empty(), "stop: nothing playing");
}

void testErrors(const std::string& good) {
    Player p(manual());
    Events ev;
    p.setListener([&](const PlayerEvent& e) { ev.add(e); });
    PlayerItem bad;
    bad.key = "bad";
    bad.open = [](int64_t, std::string* error) -> std::unique_ptr<Decoder> {
        *error = "Not found";
        return nullptr;
    };
    p.play(bad, 0);
    p.setNext(fileItem("good", good));
    const std::vector<float> out = pullAll(p, ev);
    check(ev.summary() == "error:bad advanced:good ended", "errors: a song that won't open is skipped (" + ev.summary() + ")");
    check(std::fabs(out.size() / 2 / 44100.0 - 1.0) < 0.01, "  and the next plays whole");
}

void testNullDevice(const std::string& path) {
    // The real output path: miniaudio's null device runs in real time.
    Player::Config c;
    c.nullBackend = true;
    Player p(c);
    Events ev;
    p.setListener([&](const PlayerEvent& e) { ev.add(e); });
    p.play(fileItem("a", path), 0);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(6);
    int64_t seen = 0;
    while (!ev.ended() && std::chrono::steady_clock::now() < deadline) {
        seen = std::max(seen, p.positionMs());
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    check(ev.ended(), "null device: a one-second song plays to the end in real time");
    check(seen > 300, "  the position moved with it (" + std::to_string(seen) + " ms)");
}

} // namespace

int main() {
    // Three songs cut from one signal at odd places: played back to back they must be the signal again.
    const int rate = 44100;
    const int fa = 44100 + 1234, fb = 30011, fc = 25000;
    const std::vector<int16_t> sig = makeSignal(fa + fb + fc, 0x9E3779B9u);
    const std::string a = writeWav("sonica_player_a.wav", sig.data(), fa, rate);
    const std::string b = writeWav("sonica_player_b.wav", sig.data() + fa * 2, fb, rate);
    const std::string c = writeWav("sonica_player_c.wav", sig.data() + (fa + fb) * 2, fc, rate);
    const std::vector<int16_t> one = makeSignal(44100, 7);
    const std::string s44 = writeWav("sonica_player_44.wav", one.data(), 44100, 44100);
    const std::vector<int16_t> one48 = makeSignal(48000, 8);
    const std::string s48 = writeWav("sonica_player_48.wav", one48.data(), 48000, 48000);
    const std::vector<int16_t> eight = makeSignal(16000 * 8, 9);
    const std::string s8 = writeWav("sonica_player_8s.wav", eight.data(), 16000 * 8, 16000);
    const std::vector<int16_t> three = makeSignal(16000 * 3, 10);
    const std::string s3 = writeWav("sonica_player_3s.wav", three.data(), 16000 * 3, 16000);
    const std::vector<int16_t> two = makeSignal(44100 * 2, 11);
    const std::string s2 = writeWav("sonica_player_2s.wav", two.data(), 44100 * 2, 44100);

    testByteReader(s2);
    testGapless(sig, a, b, c, fa, fb);
    testRates(s44, s48);
    testAutomixPlans();
    testAutomixOrder();
    testBeatMatchedStart();
    testCrossfade(s8, s3);
    testSeekPauseVolume(s2);
    testErrors(s44);
    testNullDevice(s44);

    for (const auto& f : {a, b, c, s44, s48, s8, s3, s2}) {
        std::error_code ec;
        std::filesystem::remove(f, ec);
    }
    std::printf("%s\n", gFailures == 0 ? "all player checks passed" : "player checks FAILED");
    return gFailures == 0 ? 0 : 1;
}
