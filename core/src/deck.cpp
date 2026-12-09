// The DJ Deck around the engine's two decks: songs loading, the music player's output, the headphones, cue points
// kept with each song, the song list, the keyboard and controllers. Translated from Sonicwave's DjEngine.kt (loading,
// cue points), DjScreen.kt's DjBrowser, DjControls.kt and DjMidi.
#include "deck.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

#include "base64.hpp"
#include "firefin/log.hpp"
#include "sonica/decoder.hpp"
#include "sonica/ring_buffer.hpp"
#if defined(SONICA_HAS_OUTPUT)
#include "sonica/audio_output.hpp"
#endif

namespace firefin {

using namespace deck_controls;
using sonica::deck::Track;

namespace {

const char* const kMidiKey = "dj.deck.midi";
const char* const kCueDeviceKey = "dj.deck.cueDevice";

std::string str(const Json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}

/** Time as m:ss. */
std::string clock(double sec) {
    const long s = std::max(0L, std::lround(sec));
    char buf[24];
    std::snprintf(buf, sizeof buf, "%ld:%02ld", s / 60, s % 60);
    return buf;
}

/** A loop's length: "4", "1/2". */
std::string beatsText(double b) {
    if (b >= 1) return std::to_string(static_cast<int>(b));
    return "1/" + std::to_string(static_cast<int>(std::lround(1 / b)));
}

std::string fixed(double v, int places) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.*f", places, v);
    return buf;
}

std::string artistOf(const Json& song) {
    if (auto a = song.find("artists"); a != song.end() && a->is_array() && !a->empty() && (*a)[0].is_object())
        return (*a)[0].value("name", std::string());
    return str(song, "albumArtist");
}

/** A beat length in ms as a tempo counted the way DJs do (78–175 BPM). */
double djBpm(double periodMs) {
    if (periodMs <= 0) return 0;
    double b = 60000.0 / periodMs;
    while (b < 78) b *= 2;
    while (b > 175) b /= 2;
    return b;
}

} // namespace

// The headphones' own sound device (where the engine has sound output).
struct DjDeck::CueOutput {
#if defined(SONICA_HAS_OUTPUT)
    sonica::AudioOutput out;
#endif
};

DjDeck::DjDeck(Host host) : host_(std::move(host)) {
    map_ = MidiMap::fromJson(host_.getSetting(kMidiKey, Json()));
    customMap_ = !map_.bindings.empty();
    if (!customMap_) map_ = MidiMap{};
    const Json cue = host_.getSetting(kCueDeviceKey, Json());
    if (cue.is_string()) cueDevice_ = cue.get<std::string>();
    seed_ = static_cast<int>(std::chrono::duration_cast<std::chrono::hours>(
                                 std::chrono::system_clock::now().time_since_epoch()).count() / 24);
    // Half a second of the headphones' sound at the highest common rate.
    cueRing_ = std::make_unique<sonica::FloatRing>(96000);
}

DjDeck::~DjDeck() {
    close();
    for (auto& s : slots_)
        if (s.cancel) s.cancel->store(true);
    for (auto& l : loaders_)
        if (l.thread.joinable()) l.thread.join();
}

// ------------------------------------------------------------------------------------------- open and close

Json DjDeck::open(const std::string& accountId) {
    const std::string output = host_.outputName ? host_.outputName() : std::string();
    {
        std::lock_guard<std::mutex> g(m_);
        open_ = true;
        outputLabel_ = output;
        if (!accountId.empty() && accountId != accountId_) {
            accountId_ = accountId;
            items_.clear();
            listVersion_++;
        }
    }
    return state();
}

void DjDeck::close() {
    mixer_.stopAll();
    mixer_.glideCrossfader(0);
    std::lock_guard<std::mutex> g(m_);
    open_ = false;
    heldKeys_.clear();
    learning_ = false;
    learnTarget_.clear();
    closeCue();
    if (taken_) {
        taken_ = false;
        host_.takeOutput(nullptr);
    }
}

void DjDeck::release() {
    std::lock_guard<std::mutex> g(m_);
    if (!taken_) return;
    mixer_.stopAll();
    closeCue();
    taken_ = false;
    host_.takeOutput(nullptr);
}

void DjDeck::say(const std::string& text) {
    message_ = text;
    messageId_++;
}

void DjDeck::after() {
    // A deck sounding takes the music player's output over (the music pauses), as a deck starting paused the
    // player in Sonicwave. With the deck closed nothing plays.
    if (!open_) {
        if (mixer_.anySounding()) mixer_.stopAll();
    } else if (!taken_ && mixer_.anySounding()) {
        host_.pauseMusic();
        host_.takeOutput([this](float* out, int frames, int rate) {
            if (cueOn_.load(std::memory_order_acquire)) {
                if (cueBuf_.size() < static_cast<size_t>(frames) * 2) cueBuf_.resize(static_cast<size_t>(frames) * 2);
                mixer_.render(out, frames, rate, cueBuf_.data());
                cueRing_->write(cueBuf_.data(), static_cast<size_t>(frames) * 2);
            } else {
                mixer_.render(out, frames, rate);
            }
        });
        taken_ = true;
    }
    if (taken_ && !cueDevice_.empty() && !cueOut_) openCue();
    for (int i = 0; i < 2; i++)
        if (mixer_.takeCuesChanged(i)) saveCues(i);
    lights();
}

// ------------------------------------------------------------------------------------------------- the state

Json DjDeck::state() {
    const sonica::deck::MixView v = mixer_.view();
    Json pending;
    Json out;
    {
        std::lock_guard<std::mutex> g(m_);
        Json decks = Json::array();
        for (int i = 0; i < 2; i++) {
            const sonica::deck::DeckView& d = v.decks[i];
            const Slot& s = slots_[i];
            const double rate = d.rate > 0 ? d.rate : 44100;
            const auto sec = [&](double frames) -> Json { return frames < 0 ? Json(nullptr) : Json(frames / rate); };
            Json hot = Json::array();
            for (double h : d.hot) hot.push_back(sec(h));
            const bool hasGrid = d.period > 0;
            const double pct = (d.ratio - 1.0) * 100;
            std::string subtitle;
            if (!d.loaded)
                subtitle = host_.computer ? std::string("Pick one below (or ⇧") + (i == 0 ? "←" : "→") + ")" : "Choose songs below";
            else if (!s.error.empty())
                subtitle = s.error;
            else if (!d.done)
                subtitle = artistOf(s.song) + " • loading " +
                           std::to_string(static_cast<int>(d.loadedFrames / std::max(1.0, d.total) * 100)) + "%";
            else
                subtitle = artistOf(s.song);
            Json o{
                {"deck", i == 0 ? "A" : "B"},
                {"song", d.loaded ? s.song : Json(nullptr)},
                {"title", d.loaded ? str(s.song, "name") : "Load a song"},
                {"subtitle", subtitle},
                {"error", s.error},
                {"loading", d.loaded && !d.done},
                {"rate", d.rate},
                {"pos", d.pos / rate},
                {"duration", d.total / rate},
                {"loaded", d.loadedFrames / rate},
                {"clock", clock(d.pos / rate)},
                {"remaining", "-" + clock(std::max(0.0, d.total - d.pos) / rate)},
                {"angle", d.loaded ? std::fmod(d.pos / rate / 1.8 * 360.0, 360.0) : 0.0},
                {"playing", d.playing},
                {"cueHeld", d.cueHeld},
                {"hotHeld", d.hotHeld},
                {"keylock", d.keylock},
                {"sync", d.sync},
                {"touching", d.touching},
                {"bpm", d.bpm},
                {"bpmNow", d.bpmNow},
                {"bpmText", hasGrid ? fixed(d.bpmNow, 1) : "— BPM"},
                {"tempo", d.tempo},
                {"tempoText", (pct >= 0 ? "+" : "") + fixed(pct, 1) + "%"},
                {"range", static_cast<int>(std::lround(d.range * 100))},
                {"rangeText", "±" + std::to_string(static_cast<int>(std::lround(d.range * 100))) + "%"},
                {"beat", hasGrid ? d.period / rate : 0.0},
                {"phase", hasGrid ? d.phase / rate : 0.0},
                {"cue", d.cue / rate},
                {"hot", hot},
                {"looping", d.looping},
                {"loopIn", sec(d.loopIn)},
                {"loopOut", d.loopOut > d.loopIn ? sec(d.loopOut) : Json(nullptr)},
                {"loopBeats", d.loopBeats},
                {"loopText", beatsText(d.loopBeats)},
                {"trim", d.trim},
                {"eqHi", d.eqHi},
                {"eqMid", d.eqMid},
                {"eqLo", d.eqLo},
                {"filter", d.filter},
                {"fader", d.fader},
                {"pfl", d.pfl},
                {"vu", d.vu},
                {"waveSteps", d.waveSteps},
                {"wavePerSec", d.waveStep > 0 ? rate / d.waveStep : 0.0},
            };
            decks.push_back(std::move(o));
        }
        Json monitor = Json::array();
        for (const auto& line : monitor_) monitor.push_back(line);
        out = Json{
            {"open", open_},
            {"playingHere", taken_},
            {"version", mixer_.version()},
            {"computer", host_.computer},
            {"output", outputLabel_},
            {"message", message_},
            {"messageId", messageId_},
            {"decks", decks},
            {"crossfader", v.crossfader},
            {"sharpCurve", v.sharpCurve},
            {"curveText", v.sharpCurve ? "Sharp fade" : "Smooth fade"},
            {"master", v.master},
            {"cueMix", v.cueMix},
            {"phones", v.phones},
            {"quantize", v.quantize},
            {"vuL", v.vuL},
            {"vuR", v.vuR},
            {"headphones", !cueDevice_.empty()},
            {"browse", Json{{"selected", selected_}, {"version", listVersion_}, {"tab", tab_ == 0 ? "sets" : tab_ == 1 ? "list" : "all"},
                            {"listCount", djList_.size()}}},
            {"midi", Json{{"devices", devices_},
                          {"mapping", map_.name},
                          {"learning", learning_},
                          {"learnTarget", learnTarget_},
                          {"learnText", !learning_ ? std::string()
                                        : learnTarget_.empty()
                                            ? std::string("Learn: click a button, knob or fader on screen, then move the one on your controller.")
                                            : "Now move the control on your controller for: " + label(learnTarget_)},
                          {"bound", [&] {
                               Json b = Json::array();
                               if (learning_) {
                                   std::set<std::string> ids;
                                   for (const auto& [k, id] : map_.bindings) ids.insert(id);
                                   for (const auto& id : ids) b.push_back(id);
                               }
                               return b;
                           }()},
                          {"monitor", monitor}}},
        };
        // A deck stopping by itself (the end of its song) turns its lights off too.
        lights();
        pending = takeLights();
    }
    sendLights(pending);
    return out;
}

// --------------------------------------------------------------------------------------------------- loading

Json DjDeck::send(const std::string& accountId, const std::vector<Json>& songs) {
    Json pending;
    int added = 0;
    {
        std::lock_guard<std::mutex> g(m_);
        if (!accountId.empty() && accountId_.empty()) accountId_ = accountId;
        for (const Json& song : songs) {
            const std::string id = str(song, "id");
            if (std::none_of(djList_.begin(), djList_.end(), [&](const Json& s) { return str(s, "id") == id; })) {
                djList_.push_back(song);
                added++;
            }
            tab_ = 1;
            selected_ = 0;
            listVersion_++;
            for (int i = 0; i < 2; i++)
                if (!mixer_.track(i)) {
                    loadLocked(i, song);
                    break;
                }
        }
        after();
        pending = takeLights();
    }
    sendLights(pending);
    const size_t n = songs.size();
    return Json{{"added", added}, {"message", n == 1 ? std::string("On the DJ Deck's list") : std::to_string(n) + " songs on the DJ Deck's list"}};
}

Json DjDeck::load(int i, const Json& song) {
    Json pending;
    {
        std::lock_guard<std::mutex> g(m_);
        loadLocked(i, song);
        after();
        pending = takeLights();
    }
    sendLights(pending);
    return state();
}

void DjDeck::loadLocked(int i, const Json& song) {
    std::string why;
    if (!mixer_.canLoad(i, &why)) {
        say(why);
        return;
    }
    // Loaders that have finished are let go of.
    for (auto it = loaders_.begin(); it != loaders_.end();) {
        if (it->done->load()) {
            if (it->thread.joinable()) it->thread.join();
            it = loaders_.erase(it);
        } else {
            ++it;
        }
    }
    Slot& s = slots_[i];
    if (s.cancel) s.cancel->store(true);
    s.song = song;
    s.error.clear();
    s.cancel = std::make_shared<std::atomic<bool>>(false);
    auto t = std::make_shared<Track>();
    mixer_.load(i, t);
    auto done = std::make_shared<std::atomic<bool>>(false);
    Loader l;
    l.done = done;
    l.thread = std::thread([this, i, t, song, cancel = s.cancel, done] {
        loadThread(i, t, song, cancel);
        done->store(true);
    });
    loaders_.push_back(std::move(l));
    listVersion_++;
}

void DjDeck::loadThread(int i, std::shared_ptr<Track> t, Json song, std::shared_ptr<std::atomic<bool>> cancel) {
    const auto fail = [&](const std::string& why) {
        t->finish();
        std::lock_guard<std::mutex> g(m_);
        if (mixer_.track(i) == t) slots_[i].error = why;
    };
    std::string err;
    std::unique_ptr<sonica::Decoder> dec = host_.open(song, &err);
    if (!dec) {
        log::warn("dj", "A song couldn't go on deck " + std::string(i == 0 ? "A" : "B") + ": " + err);
        fail("This song isn't available to load");
        return;
    }
    const int64_t runtime = song.value("runtimeMs", int64_t{0});
    t->begin(dec->rate(), runtime > 0 ? runtime : dec->durationMs());
    const std::string accountId = str(song, "accountId");
    const std::string id = str(song, "id");
    // The beat grid from the analyzer, when it has measured the song.
    if (host_.beat)
        if (auto b = host_.beat(accountId, id)) t->setGrid(b->first, b->second);
    // The cue points kept for this song, in its frames: used only when its rate is the same.
    const Json saved = host_.getSetting("dj.deck.cues." + accountId + ":" + id, Json());
    if (saved.is_object() && saved.value("rate", 0) == t->rate()) {
        std::array<double, 8> hot;
        hot.fill(-1);
        if (auto h = saved.find("hot"); h != saved.end() && h->is_array())
            for (size_t k = 0; k < std::min<size_t>(8, h->size()); k++)
                if ((*h)[k].is_number()) hot[k] = (*h)[k].get<double>();
        mixer_.restoreCues(i, t.get(), saved.value("cue", 0.0), hot);
    }
    std::vector<float> buf;
    std::vector<float> stereo;
    const int ch = dec->channels();
    while (!cancel->load() && !t->done()) {
        buf.clear();
        const int n = dec->read(buf);
        if (n <= 0) break;
        if (ch == 2) {
            t->append(buf.data(), n);
        } else {
            // Mono doubled; more than two channels (karaoke stems) as their first two.
            stereo.resize(static_cast<size_t>(n) * 2);
            for (int k = 0; k < n; k++) {
                stereo[static_cast<size_t>(k) * 2] = buf[static_cast<size_t>(k) * ch];
                stereo[static_cast<size_t>(k) * 2 + 1] = buf[static_cast<size_t>(k) * ch + (ch > 1 ? 1 : 0)];
            }
            t->append(stereo.data(), n);
        }
    }
    t->finish();
    if (t->loaded() == 0) {
        fail(cancel->load() ? std::string() : "The song couldn't be loaded");
        return;
    }
    // Not measured by the analyzer: the beats measured here, from the song in memory.
    if (t->period() <= 0 && t->loaded() > t->rate() * 20 && !cancel->load())
        if (auto m = sonica::deck::measure(*t)) t->setGrid(m->periodMs, m->phaseMs);
}

void DjDeck::saveCues(int i) {
    const auto t = mixer_.track(i);
    const Slot& s = slots_[i];
    if (!t || s.song.is_null() || t->rate() <= 0) return;
    const auto [cue, hot] = mixer_.cues(i);
    Json h = Json::array();
    for (double x : hot) h.push_back(x);
    host_.setSetting("dj.deck.cues." + str(s.song, "accountId") + ":" + str(s.song, "id"),
                     Json{{"rate", t->rate()}, {"cue", cue}, {"hot", h}});
}

// ------------------------------------------------------------------------------------------------- controls

void DjDeck::press(const std::string& id, bool down) {
    Json pending;
    {
        std::lock_guard<std::mutex> g(m_);
        controlPress(id, down);
        after();
        pending = takeLights();
    }
    sendLights(pending);
}

void DjDeck::set(const std::string& id, double value) {
    Json pending;
    {
        std::lock_guard<std::mutex> g(m_);
        const float v = static_cast<float>(value);
        const int deck = deckOf(id);
        const std::string what = deck >= 0 ? id.substr(2) : id;
        if (deck < 0) {
            if (id == "mix.xfader") mixer_.setCrossfader(v);
            else if (id == "mix.master") mixer_.setMaster(v);
            else if (id == "mix.cueMix") mixer_.setCueMix(v);
            else if (id == "mix.phones") mixer_.setPhones(v);
        } else if (what == "tempo") mixer_.setTempo(deck, v);
        else if (what == "fader") mixer_.setFader(deck, v);
        else if (what == "trim") mixer_.setTrim(deck, v);
        else if (what == "eqHi") mixer_.setEq(deck, 2, v);
        else if (what == "eqMid") mixer_.setEq(deck, 1, v);
        else if (what == "eqLo") mixer_.setEq(deck, 0, v);
        else if (what == "filter") mixer_.setFilter(deck, v);
        else if (what == "seek") mixer_.seekTo(deck, std::clamp(value, 0.0, 1.0));
        after();
        pending = takeLights();
    }
    sendLights(pending);
}

void DjDeck::jog(int i, double revolutions) {
    mixer_.jog(i, revolutions);
}

void DjDeck::controlPress(const std::string& id, bool down) {
    const int deck = deckOf(id);
    if (deck < 0) {
        if (id == "browse.load") {
            if (down) loadSelected(-1);
        } else if (id == "mix.center") {
            if (down) mixer_.setCrossfader(0);
        } else if (id == "mix.curve") {
            if (down) mixer_.toggleCurve();
        } else if (id == "mix.quantize") {
            if (down) mixer_.toggleQuantize();
        } else if (id == "shift") {
            shift_ = down;
        }
        return;
    }
    const std::string what = id.substr(2);
    const auto numberAfter = [&](const char* prefix) -> std::optional<double> {
        const size_t n = std::char_traits<char>::length(prefix);
        if (what.size() <= n || what.compare(0, n, prefix) != 0) return std::nullopt;
        try {
            size_t used = 0;
            const double v = std::stod(what.substr(n), &used);
            if (used != what.size() - n) return std::nullopt;
            return v;
        } catch (const std::exception&) {
            return std::nullopt;
        }
    };
    if (what == "play") {
        if (down) mixer_.play(deck);
    } else if (what == "cue") {
        if (shift_ && down) mixer_.seekTo(deck, 0);
        else if (down) mixer_.cueDown(deck);
        else mixer_.cueUp(deck);
    } else if (what == "sync") {
        std::string why;
        if (down && !mixer_.toggleSync(deck, &why) && !why.empty()) say(why);
    } else if (what == "keylock") {
        if (down) mixer_.toggleKeylock(deck);
    } else if (what == "pfl") {
        if (down && mixer_.togglePfl(deck) && !cueOn_.load()) {
            say(host_.computer ? "To hear CUE in headphones, pick a headphones output in the DJ Deck's settings (⚙)"
                               : "CUE needs a second output for headphones (a DJ controller or USB sound card on a computer)");
        }
    } else if (what == "load") {
        if (down) loadSelected(deck);
    } else if (what.rfind("hot", 0) == 0 && what.size() > 6 && what.substr(what.size() - 6) == ".clear") {
        if (down) mixer_.hotClear(deck, std::atoi(what.substr(3).c_str()) - 1);
    } else if (auto n = numberAfter("hot")) {
        const int k = static_cast<int>(*n) - 1;
        if (shift_) {
            if (down) mixer_.hotClear(deck, k);
        } else if (down) {
            mixer_.hotDown(deck, k);
        } else {
            mixer_.hotUp(deck, k);
        }
    } else if (what == "loop") {
        if (down) mixer_.autoLoop(deck);
    } else if (auto beats = numberAfter("loop")) {
        if (down) mixer_.loopPad(deck, *beats);
    } else if (what == "loopHalf") {
        if (down) mixer_.loopHalve(deck);
    } else if (what == "loopDouble") {
        if (down) mixer_.loopDouble(deck);
    } else if (what == "loopIn") {
        if (down) mixer_.loopIn(deck);
    } else if (what == "loopOut") {
        if (down) mixer_.loopOut(deck);
    } else if (what == "reloop") {
        if (down) mixer_.reloop(deck);
    } else if (what == "jumpBack") {
        if (down) mixer_.beatJump(deck, -(shift_ ? 16.0 : 4.0));
    } else if (what == "jumpFwd") {
        if (down) mixer_.beatJump(deck, shift_ ? 16.0 : 4.0);
    } else if (auto jump = numberAfter("jump")) {
        if (down) mixer_.beatJump(deck, *jump);
    } else if (what == "nudgeDown") {
        mixer_.nudge(deck, down ? -1 : 0);
    } else if (what == "nudgeUp") {
        mixer_.nudge(deck, down ? 1 : 0);
    } else if (what == "tempoDown") {
        if (down) mixer_.tempoBy(deck, shift_ ? -10 : -1);
    } else if (what == "tempoUp") {
        if (down) mixer_.tempoBy(deck, shift_ ? 10 : 1);
    } else if (what == "tempoReset") {
        if (down) mixer_.setTempo(deck, 0);
    } else if (what == "range") {
        if (down) mixer_.cycleRange(deck);
    } else if (what == "jogTouch") {
        mixer_.jogTouch(deck, down);
    } else if (what == "killLo") {
        if (down) mixer_.killEq(deck, 0);
    } else if (what == "killMid") {
        if (down) mixer_.killEq(deck, 1);
    } else if (what == "killHi") {
        if (down) mixer_.killEq(deck, 2);
    }
}

void DjDeck::controlValue(const std::string& id, float v, bool inverted) {
    const float x = inverted ? 1.f - v : v;
    const float c = x * 2.f - 1.f;
    const int deck = deckOf(id);
    if (deck < 0) {
        if (id == "mix.xfader") mixer_.setCrossfader(c);
        else if (id == "mix.master") mixer_.setMaster(x);
        else if (id == "mix.cueMix") mixer_.setCueMix(x);
        else if (id == "mix.phones") mixer_.setPhones(x);
        return;
    }
    // Knobs have a small dead zone in the middle, so "centre" is easy to find by hand.
    const auto centred = [](float y) { return std::fabs(y) < 0.04f ? 0.f : y; };
    const std::string what = id.substr(2);
    if (what == "tempo") mixer_.setTempo(deck, centred(c));
    else if (what == "fader") mixer_.setFader(deck, x);
    else if (what == "trim") mixer_.setTrim(deck, centred(c) * 12.f);
    else if (what == "eqHi") mixer_.setEq(deck, 2, centred(c));
    else if (what == "eqMid") mixer_.setEq(deck, 1, centred(c));
    else if (what == "eqLo") mixer_.setEq(deck, 0, centred(c));
    else if (what == "filter") mixer_.setFilter(deck, centred(c));
}

void DjDeck::controlStep(const std::string& id, int steps, int perRev) {
    const int deck = deckOf(id);
    if (deck < 0) {
        if (id == "browse") moveSelected(steps);
        return;
    }
    const std::string what = id.substr(2);
    if (what == "jog" || what == "jogRing") mixer_.jog(deck, static_cast<double>(steps) / perRev);
    else if (what == "jogSearch") mixer_.jog(deck, steps * 8.0 / perRev);
}

Json DjDeck::key(const std::string& k, bool down, bool shift) {
    Json pending;
    Json out{{"handled", true}};
    {
        std::lock_guard<std::mutex> g(m_);
        shift_ = shift;
        if (k == "left" || k == "right") {
            const int dir = k == "left" ? -1 : 1;
            if (down) {
                if (shift) loadSelected(dir < 0 ? 0 : 1);
                else {
                    mixer_.glideCrossfader(dir);
                    glide_ = dir;
                }
            } else if (glide_ == dir) {
                mixer_.glideCrossfader(0);
                glide_ = 0;
            }
        } else if (k == "up" || k == "down") {
            if (down) moveSelected(k == "up" ? -1 : 1);
        } else if (k == "/" && shift) {
            out["help"] = down;
        } else {
            const std::string id = keyControl(k, shift);
            if (id.empty()) {
                out["handled"] = false;
            } else if (!down || heldKeys_.insert(k).second) {
                if (!down) heldKeys_.erase(k);
                // Shift is the second function for most keys (handled by the control), not a different control.
                controlPress(id, down);
            }
        }
        after();
        pending = takeLights();
    }
    sendLights(pending);
    return out;
}

// ------------------------------------------------------------------------------------------------ song list

void DjDeck::moveSelected(int steps) {
    if (items_.empty()) return;
    selected_ = std::clamp(selected_ + steps, 0, static_cast<int>(items_.size()) - 1);
}

void DjDeck::loadSelected(int deck) {
    if (selected_ < 0 || selected_ >= static_cast<int>(items_.size())) return;
    int d = deck;
    if (d < 0) {
        for (int i = 0; i < 2 && d < 0; i++)
            if (!mixer_.track(i)) d = i;
        const auto v = mixer_.view();
        for (int i = 0; i < 2 && d < 0; i++)
            if (!v.decks[i].playing) d = i;
        if (d < 0) return;
    }
    loadLocked(d, items_[static_cast<size_t>(selected_)]);
}

void DjDeck::refreshSets(const std::string& accountId) {
    const auto now = std::chrono::steady_clock::now();
    if (setsAccount_ == accountId && !setSongs_.empty() && now - setsAt_ < std::chrono::minutes(10)) return;
    setSongs_.clear();
    if (host_.allSongs && !accountId.empty()) host_.allSongs(accountId, setSongs_);
    setsAccount_ = accountId;
    setsAt_ = now;
}

Json DjDeck::browse(const Json& p) {
    std::lock_guard<std::mutex> g(m_);
    bool again = items_.empty() || (p.is_object() && p.value("refresh", false));
    if (!p.is_object()) return browseLocked();
    if (const std::string a = str(p, "accountId"); !a.empty() && a != accountId_) accountId_ = a, again = true;
    if (const std::string t = str(p, "tab"); !t.empty()) {
        const int tab = t == "sets" ? 0 : t == "list" ? 1 : 2;
        if (tab != tab_) tab_ = tab, selected_ = 0, again = true;
    }
    if (p.contains("query") && p["query"].is_string() && p["query"].get<std::string>() != query_) {
        query_ = p["query"].get<std::string>();
        selected_ = 0;
        if (!query_.empty() && tab_ == 1) tab_ = 2;
        again = true;
    }
    if (const std::string s = str(p, "style"); !s.empty() && s != style_) style_ = s, selected_ = 0, again = true;
    if (p.value("newSet", false)) seed_++, selected_ = 0, again = true;
    if (again || listVersion_ != builtVersion_) {
        items_.clear();
        picks_.clear();
        styleCounts_.clear();
        std::string q = query_;
        for (char& c : q) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        const auto keep = [&](const Json& s) {
            if (q.empty()) return true;
            for (const std::string& f : {str(s, "name"), artistOf(s), str(s, "album")}) {
                std::string l = f;
                for (char& c : l) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (l.find(q) != std::string::npos) return true;
            }
            return false;
        };
        if (tab_ == 0) {
            refreshSets(accountId_);
            for (const auto& st : deck_sets::styles()) {
                const size_t n = deck_sets::candidates(st, setSongs_).size();
                if (n >= 8) styleCounts_.emplace_back(st.id, static_cast<int>(n));
            }
            if (!styleCounts_.empty() && std::none_of(styleCounts_.begin(), styleCounts_.end(), [&](const auto& c) { return c.first == style_; }))
                style_ = styleCounts_.front().first;
            if (const deck_sets::Style* st = deck_sets::style(style_); st && !styleCounts_.empty()) {
                picks_ = deck_sets::build(*st, setSongs_, seed_);
                std::vector<std::string> ids;
                for (const auto& pk : picks_) ids.push_back(pk.id);
                const Json songs = host_.songsById ? host_.songsById(accountId_, ids) : Json::array();
                // In the set's order, with each song's pick beside it.
                std::vector<deck_sets::Pick> kept;
                for (const auto& pk : picks_)
                    for (const auto& s : songs)
                        if (str(s, "id") == pk.id) {
                            items_.push_back(s);
                            kept.push_back(pk);
                            break;
                        }
                picks_ = kept;
            }
        } else if (tab_ == 1) {
            for (const auto& s : djList_)
                if (keep(s)) items_.push_back(s);
        } else if (host_.songs && !accountId_.empty()) {
            const Json page = host_.songs(accountId_, Json{{"search", query_}, {"limit", 300}, {"sortBy", "name"}});
            if (auto it = page.find("items"); it != page.end() && it->is_array())
                for (const auto& s : *it) items_.push_back(s);
        }
        // Each song's tempo, counted the way DJs do (a set's own from its picks).
        itemBpm_.assign(items_.size(), 0);
        for (size_t k = 0; k < items_.size(); k++) {
            if (tab_ == 0 && k < picks_.size()) itemBpm_[k] = std::lround(picks_[k].bpm);
            else if (host_.beat)
                if (auto beat = host_.beat(str(items_[k], "accountId"), str(items_[k], "id"))) itemBpm_[k] = std::lround(djBpm(beat->first));
        }
        builtVersion_ = listVersion_;
        if (selected_ >= static_cast<int>(items_.size())) selected_ = std::max(0, static_cast<int>(items_.size()) - 1);
    }
    if (p.contains("select") && p["select"].is_number_integer())
        selected_ = std::clamp(p["select"].get<int>(), 0, std::max(0, static_cast<int>(items_.size()) - 1));
    if (p.contains("move") && p["move"].is_number_integer()) moveSelected(p["move"].get<int>());
    return browseLocked();
}

Json DjDeck::browseLocked() {
    Json items = Json::array();
    const auto a = mixer_.track(0), b = mixer_.track(1);
    const std::string onA = a ? str(slots_[0].song, "id") : "", onB = b ? str(slots_[1].song, "id") : "";
    for (size_t k = 0; k < items_.size(); k++) {
        const Json& s = items_[k];
        const std::string id = str(s, "id");
        Json row{{"song", s}, {"onDeck", id == onA ? 0 : id == onB ? 1 : -1}};
        if (k < itemBpm_.size() && itemBpm_[k] > 0) row["bpm"] = itemBpm_[k];
        if (tab_ == 0 && k < picks_.size()) row["energy"] = picks_[k].energy;
        items.push_back(std::move(row));
    }
    Json styles = Json::array();
    for (const auto& [id, n] : styleCounts_) {
        const deck_sets::Style* st = deck_sets::style(id);
        styles.push_back(Json{{"id", id}, {"name", st->name}, {"count", n}, {"text", st->name + " · " + std::to_string(n)}});
    }
    const deck_sets::Style* st = tab_ == 0 && !styleCounts_.empty() ? deck_sets::style(style_) : nullptr;
    std::string empty;
    if (items_.empty())
        empty = tab_ == 0 ? "No sets yet: they're made from songs whose tempo has been measured (that happens in the background as you listen)."
                : tab_ == 1 ? "Songs you send here (song menu → Send to DJ Deck) wait in this list."
                            : "No songs match.";
    return Json{
        {"tab", tab_ == 0 ? "sets" : tab_ == 1 ? "list" : "all"},
        {"tabs", Json::array({Json{{"id", "sets"}, {"title", "Sets"}},
                              Json{{"id", "list"}, {"title", "DJ list (" + std::to_string(djList_.size()) + ")"}},
                              Json{{"id", "all"}, {"title", "All songs"}}})},
        {"query", query_},
        {"style", st ? st->id : ""},
        {"styles", styles},
        {"tip", st ? st->tip : ""},
        {"items", items},
        {"selected", selected_},
        {"version", listVersion_},
        {"empty", empty},
    };
}

Json DjDeck::useSetSettings() {
    {
        std::lock_guard<std::mutex> g(m_);
        if (const deck_sets::Style* st = deck_sets::style(style_)) {
            if (mixer_.view().sharpCurve != st->sharp) mixer_.toggleCurve();
            mixer_.setLoopBeats(st->loop);
            say(st->name + ": " + (st->sharp ? "sharp" : "smooth") + " crossfader, " + std::to_string(static_cast<int>(st->loop)) +
                "-beat loops");
        }
    }
    return state();
}

Json DjDeck::queueSet() {
    std::lock_guard<std::mutex> g(m_);
    if (tab_ == 0)
        for (const auto& s : items_) {
            const std::string id = str(s, "id");
            if (std::none_of(djList_.begin(), djList_.end(), [&](const Json& x) { return str(x, "id") == id; })) djList_.push_back(s);
        }
    listVersion_++;
    builtVersion_ = listVersion_;  // the set shown stays as it is
    return browseLocked();
}

// ----------------------------------------------------------------------------------------------- waveforms

Json DjDeck::wave(int i, int from) {
    const auto t = mixer_.track(i);
    if (!t) return Json{{"from", 0}, {"steps", 0}, {"data", ""}, {"done", false}};
    const int steps = t->waveSteps();
    const int start = std::clamp(from, 0, steps);
    const std::string bytes(reinterpret_cast<const char*>(t->wave()) + static_cast<size_t>(start) * 3,
                            static_cast<size_t>(steps - start) * 3);
    return Json{{"from", start},
                {"steps", steps},
                {"step", t->waveStep()},
                {"rate", t->rate()},
                {"perSec", static_cast<double>(t->rate()) / t->waveStep()},
                {"total", static_cast<double>(t->total()) / t->rate()},
                {"done", t->done()},
                {"data", base64::encode(bytes)}};
}

// ---------------------------------------------------------------------------------------------- controllers

void DjDeck::midiDevices(const std::vector<std::string>& names) {
    Json pending;
    {
        std::lock_guard<std::mutex> g(m_);
        for (const auto& n : names)
            if (std::find(devices_.begin(), devices_.end(), n) == devices_.end()) {
                // A controller connected: its built-in mapping unless one was learned.
                if (!customMap_ || map_.bindings.empty())
                    if (const MidiMap* m = MidiMap::forDevice(n)) map_ = *m;
            }
        devices_ = names;
        lit_.clear();
        lights();
        pending = takeLights();
    }
    sendLights(pending);
}

void DjDeck::midiLog(const std::string& s) {
    monitor_.push_back(s);
    while (monitor_.size() > 30) monitor_.pop_front();
}

void DjDeck::midi(const std::vector<std::array<int, 3>>& messages) {
    Json pending;
    {
        std::lock_guard<std::mutex> g(m_);
        for (const auto& msg : messages) {
            const int status = msg[0], d1 = msg[1] & 0x7F, d2 = msg[2] & 0x7F;
            const int type = status & 0xF0;
            const int ch = status & 0x0F;
            if (type != 0x90 && type != 0x80 && type != 0xB0) continue;
            const bool cc = type == 0xB0;
            const MidiKey k{cc, ch, d1};
            if (learning_ && !learnTarget_.empty() && (cc || (type == 0x90 && d2 > 0))) {
                // Learn: this message now does the control picked on screen.
                map_.bindings[k] = learnTarget_;
                const bool edited = map_.name.size() >= 8 && map_.name.substr(map_.name.size() - 8) == "(edited)";
                if (map_.name == "None" || map_.name.empty()) map_.name = "Custom";
                else if (!edited && map_.name != "Custom") map_.name += " (edited)";
                customMap_ = true;
                host_.setSetting(kMidiKey, map_.toJson());
                midiLog(k.text() + " → " + label(learnTarget_) + " (learned)");
                learnTarget_.clear();
                continue;
            }
            const auto stepper = [](const std::string& id) {
                const auto ends = [&](const char* e) {
                    const size_t n = std::char_traits<char>::length(e);
                    return id.size() >= n && id.compare(id.size() - n, n, e) == 0;
                };
                return id == "browse" || ends(".jog") || ends(".jogRing") || ends(".jogSearch");
            };
            std::string id;
            if (auto it = map_.bindings.find(k); it != map_.bindings.end()) id = it->second;
            float value = d2 / 127.f;
            if (cc && id.empty() && d1 >= 0x20 && d1 <= 0x3F) {
                // The fine half of a 14-bit fader: combined with the coarse half sent just before.
                const MidiKey coarse{true, ch, d1 - 0x20};
                auto it = map_.bindings.find(coarse);
                if (it == map_.bindings.end()) {
                    midiLog(k.text() + " = " + std::to_string(d2));
                    continue;
                }
                id = it->second;
                auto hi = msb_.find(coarse);
                if (hi == msb_.end() || stepper(id)) continue;
                value = (hi->second * 128 + d2) / 16383.f;
            } else if (cc && !id.empty() && !stepper(id)) {
                msb_[k] = d2;
            }
            if (id.empty()) {
                midiLog(k.text() + " = " + std::to_string(d2));
                continue;
            }
            if (monitor_.empty() || monitor_.back().rfind(k.text(), 0) != 0)
                midiLog(k.text() + " = " + std::to_string(d2) + " → " + label(id));
            if (stepper(id)) {
                // Relative: 64 = still; above turns forward, below backward (Pioneer's jog wheels and browse knob).
                const int steps = id == "browse" ? (d2 >= 1 && d2 <= 63 ? d2 : d2 > 64 ? d2 - 128 : 0) : d2 - 64;
                if (steps != 0) controlStep(id, steps, map_.jogPerRev);
            } else if (cc) {
                controlValue(id, value, map_.inverted.count(id) > 0);
            } else {
                controlPress(id, type == 0x90 && d2 > 0);
            }
        }
        after();
        pending = takeLights();
    }
    sendLights(pending);
}

Json DjDeck::learn(bool on, const std::string& target, bool hasTarget) {
    {
        std::lock_guard<std::mutex> g(m_);
        if (hasTarget) {
            learning_ = true;
            learnTarget_ = target;
        } else {
            learning_ = on;
            learnTarget_.clear();
        }
    }
    return state();
}

void DjDeck::usePreset(const std::string& name) {
    Json pending;
    {
        std::lock_guard<std::mutex> g(m_);
        if (name == "pioneer400") {
            map_ = MidiMap::pioneer400();
        } else {
            // Undo learned: the connected controller's own mapping, or none.
            map_ = MidiMap{};
            for (const auto& d : devices_)
                if (const MidiMap* m = MidiMap::forDevice(d)) {
                    map_ = *m;
                    break;
                }
        }
        customMap_ = false;
        host_.setSetting(kMidiKey, Json());
        lit_.clear();
        lights();
        pending = takeLights();
    }
    sendLights(pending);
}

void DjDeck::lights() {
    if (devices_.empty()) return;
    const sonica::deck::MixView v = mixer_.view();
    for (const auto& [k, id] : map_.bindings) {
        if (k.cc) continue;
        const int deck = deckOf(id);
        if (deck < 0) continue;
        const sonica::deck::DeckView& d = v.decks[deck];
        const std::string what = id.substr(2);
        bool on;
        if (what == "play") on = d.playing;
        else if (what == "cue") on = d.loaded && !d.playing;
        else if (what == "sync") on = d.sync;
        else if (what == "pfl") on = d.pfl;
        else if (what == "keylock") on = d.keylock;
        else if (what == "loop" || what == "reloop" || what == "loopIn" || what == "loopOut") on = d.looping;
        else if (what.rfind("hot", 0) == 0 && what.find(".clear") == std::string::npos) {
            const int n = std::atoi(what.substr(3).c_str());
            on = n >= 1 && n <= 8 && d.hot[static_cast<size_t>(n - 1)] >= 0;
        } else continue;
        auto it = lit_.find(k);
        if (it == lit_.end() || it->second != on) {
            lit_[k] = on;
            pendingLights_.push_back(Json::array({0x90 | k.ch, k.num, on ? 0x7F : 0x00}));
        }
    }
}

Json DjDeck::takeLights() {
    Json out = Json::array();
    for (auto& l : pendingLights_) out.push_back(std::move(l));
    pendingLights_.clear();
    return out;
}

void DjDeck::sendLights(const Json& messages) {
    if (messages.is_array() && !messages.empty() && host_.emit) host_.emit("dj.deck.lights", Json{{"messages", messages}});
}

// ------------------------------------------------------------------------------------------- the headphones

Json DjDeck::outputs() {
    Json list = Json::array();
#if defined(SONICA_HAS_OUTPUT)
    for (const auto& d : sonica::AudioOutput::devices())
        list.push_back(Json{{"id", d.id}, {"name", d.name}, {"default", d.isDefault}});
#endif
    std::lock_guard<std::mutex> g(m_);
    return Json{{"outputs", list}, {"cueDevice", cueDevice_}, {"output", outputLabel_}, {"computer", host_.computer}};
}

void DjDeck::setCueDevice(const std::string& id) {
    std::lock_guard<std::mutex> g(m_);
    cueDevice_ = id;
    host_.setSetting(kCueDeviceKey, id.empty() ? Json() : Json(id));
    closeCue();
    if (taken_ && !cueDevice_.empty()) openCue();
}

void DjDeck::openCue() {
#if defined(SONICA_HAS_OUTPUT)
    const int rate = mixer_.outRate();
    if (rate <= 0 || cueDevice_.empty()) return;
    auto cue = std::make_unique<CueOutput>();
    sonica::AudioOutput* out = &cue->out;
    sonica::AudioOutput::Config c;
    c.sampleRate = rate;
    c.deviceId = cueDevice_;
    c.periodMs = 20;
    std::string err;
    sonica::FloatRing* ring = cueRing_.get();
    if (!out->open(c, [ring](float* o, int frames, int channels) {
            const size_t got = ring->read(o, static_cast<size_t>(frames) * 2);
            std::fill(o + got, o + static_cast<size_t>(frames) * channels, 0.f);
        }, &err)) {
        log::warn("dj", "The headphones output couldn't be opened: " + err);
        cueDevice_.clear();
        say("The headphones output couldn't be opened");
        return;
    }
    if (out->sampleRate() != rate) {
        // Two devices at different rates can't share the mix (as in Sonicwave: no headphones then).
        out->close();
        log::warn("dj", "The headphones output runs at another rate than the main output");
        return;
    }
    cueRing_->clear();
    out->start();
    cueOut_ = std::move(cue);
    cueOn_.store(true, std::memory_order_release);
#endif
}

void DjDeck::closeCue() {
    cueOn_.store(false, std::memory_order_release);
#if defined(SONICA_HAS_OUTPUT)
    if (cueOut_) {
        cueOut_->out.stop();
        cueOut_->out.close();
    }
#endif
    cueOut_.reset();
}

} // namespace firefin
