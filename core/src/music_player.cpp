// The music player: the queue played through the Sonica engine. Songs are fetched through the app's own HTTP
// (ByteStream), the next song is always handed to the engine ahead of time (so it can join gaplessly, or blend
// when a crossfade is on), and a ticker tells the server what's playing: started, every 10 seconds, paused, and
// stopped (with the whole length when a song played to its end, so it counts as played).
#include <algorithm>
#include <map>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <optional>
#include <set>

#include "firefin/error.hpp"
#include "firefin/log.hpp"
#include "firefin/music.hpp"
#include "autoeq.hpp"
#include "sonica/automix.hpp"
#include "sonica/dsp/eq_math.hpp"
#include "sound.hpp"
#include "sonica/decoder.hpp"

#if defined(SONICA_HAS_FFMPEG) && defined(SONICA_HAS_OUTPUT)
#define FIREFIN_MUSIC_PLAYER 1
#include "sonica/decoder.hpp"
#include "sonica/player.hpp"
#endif

namespace firefin {
namespace {
// Songs up to this size come down whole in the background (in memory), so seeking is instant.
constexpr long long kWholeSongBytes = 160LL * 1024 * 1024;
} // namespace


namespace {

float num(const Json& j, const char* key, float fallback) {
    const auto it = j.find(key);
    return it != j.end() && it->is_number() ? it->get<float>() : fallback;
}

bool flagOf(const Json& j, const char* key, bool fallback) {
    const auto it = j.find(key);
    return it != j.end() && it->is_boolean() ? it->get<bool>() : fallback;
}

std::string str(const Json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}

} // namespace

const std::array<std::string, 7> kRadioModes = {"off", "sonic", "similar", "continuous", "album", "reshuffle", "random"};
const std::array<std::string, 7> kDjMoods = {"normal", "hype", "chill", "sassy", "angry", "sad", "funny"};

MusicSettings MusicSettings::fromJson(const Json& j) {
    MusicSettings s;
    if (!j.is_object()) return s;
    s.crossfadeSec = std::clamp(static_cast<int>(num(j, "crossfadeSec", 0)), 0, 12);
    s.crossfadeSameAlbum = flagOf(j, "crossfadeSameAlbum", true);
    s.automix = flagOf(j, "automix", true);
    s.automixOrder = flagOf(j, "automixOrder", true);
    s.radioMode = str(j, "radioMode");
    if (std::find(kRadioModes.begin(), kRadioModes.end(), s.radioMode) == kRadioModes.end()) s.radioMode = "off";
    s.automixBeats = static_cast<int>(num(j, "automixBeats", 16));
    if (s.automixBeats != 8 && s.automixBeats != 32) s.automixBeats = 16;
    s.automixStyle = str(j, "automixStyle");
    s.automixStretch = std::clamp(static_cast<int>(num(j, "automixStretch", 8)), 2, 16);
    s.djVoice = str(j, "djVoice");
    s.djMood = str(j, "djMood");
    if (std::find(kDjMoods.begin(), kDjMoods.end(), s.djMood) == kDjMoods.end()) s.djMood = "normal";
    s.djFallback = flagOf(j, "djFallback", false);
    if (s.automixStyle != "blend" && s.automixStyle != "bassswap" && s.automixStyle != "filter" && s.automixStyle != "echo")
        s.automixStyle = "mix";
    s.leveling = str(j, "leveling");
    if (s.leveling != "off" && s.leveling != "track") s.leveling = "track";
    s.volume = std::clamp(num(j, "volume", 1.f), 0.f, 1.f);
    if (auto it = j.find("sound"); it != j.end() && it->is_object()) s.sound = *it;
    s.speed = std::clamp(num(j, "speed", 1.f), 0.5f, 3.f);
    s.pitch = std::clamp(num(j, "pitch", 1.f), 0.5f, 2.f);
    s.skipSilence = flagOf(j, "skipSilence", false);
    s.streamKbps = std::clamp(static_cast<int>(num(j, "streamKbps", 0)), 0, 10000);
    s.mobileKbps = std::clamp(static_cast<int>(num(j, "mobileKbps", 192)), 0, 10000);
    s.onlineLyrics = flagOf(j, "onlineLyrics", true);
    s.keepScreenOn = flagOf(j, "keepScreenOn", true);
    s.discArt = flagOf(j, "discArt", true);
    s.vizPulse = flagOf(j, "vizPulse", true);
    return s;
}

Json MusicSettings::toJson() const {
    return Json{{"crossfadeSec", crossfadeSec},
                {"crossfadeSameAlbum", crossfadeSameAlbum},
                {"automix", automix},
                {"automixOrder", automixOrder},
                {"radioMode", radioMode},
                {"automixBeats", automixBeats},
                {"automixStyle", automixStyle},
                {"automixStretch", automixStretch},
                {"djVoice", djVoice},
                {"djMood", djMood},
                {"djFallback", djFallback},
                {"leveling", leveling},
                {"volume", volume},
                {"sound", sound},
                {"speed", speed},
                {"pitch", pitch},
                {"skipSilence", skipSilence},
                {"streamKbps", streamKbps},
                {"mobileKbps", mobileKbps},
                {"onlineLyrics", onlineLyrics},
                {"keepScreenOn", keepScreenOn},
                {"discArt", discArt},
                {"vizPulse", vizPulse}};
}

Json automixSettings(const MusicSettings& s) {
    const auto toggle = [](const char* setting, const char* title, const char* detail, bool value) {
        return Json{{"setting", setting}, {"kind", "switch"}, {"title", title}, {"detail", detail}, {"value", value}};
    };
    const auto choice = [](const char* setting, const char* title, const Json& value, const Json& options) {
        return Json{{"setting", setting}, {"kind", "choice"}, {"title", title}, {"value", value}, {"options", options}};
    };
    const auto option = [](const Json& value, const std::string& title) { return Json{{"value", value}, {"title", title}}; };
    const char* automixDetail =
        "Songs blend beat to beat, like a DJ. Songs that don't match blend over the crossfade length (6 seconds when "
        "it's off).";
    Json rows = Json::array();
    if (!s.automix) {
        // The crossfade's own switch for albums (with Automix on, its Blend inside an album below).
        if (s.crossfadeSec > 0)
            rows.push_back(toggle("crossfadeSameAlbum", "Crossfade inside an album", "Off keeps albums and live sets seamless",
                                  s.crossfadeSameAlbum));
        rows.push_back(toggle("automix", "Automix", automixDetail, false));
        return Json{{"rows", rows}};
    }
    rows.push_back(toggle("automix", "Automix", automixDetail, true));
    Json styles = Json::array();
    for (const auto& st : sonica::automix::styles()) styles.push_back(option(st.id, st.name));
    Json style = choice("automixStyle", "Style", s.automixStyle, styles);
    style["note"] = sonica::automix::styleHelp(s.automixStyle);
    rows.push_back(style);
    rows.push_back(choice("automixBeats", "Blend length", s.automixBeats,
                          Json::array({option(8, "Short (8 beats, about 4 seconds)"), option(16, "Medium (16 beats, about 8 seconds)"),
                                       option(32, "Long (32 beats, about 16 seconds)")})));
    rows.push_back(toggle("automixOrder", "Pick songs that mix",
                          "Plays songs next that blend: shuffle and radio go in tempo order, and in a playlist a song "
                          "coming up soon that blends better moves up to play next. Albums play in order.",
                          s.automixOrder));
    rows.push_back(choice("automixStretch", "Tempo matching", s.automixStretch,
                          Json::array({option(4, "Gentle: nudge tempo up to 4%"), option(8, "Normal: up to 8%"),
                                       option(12, "Wide: up to 12% (more blends, more audible)")})));
    rows.push_back(toggle("crossfadeSameAlbum", "Blend inside an album", "Off keeps albums and live sets exactly as recorded",
                          s.crossfadeSameAlbum));
    return Json{{"rows", rows}};
}

sonica::SoundSettings soundFrom(const Json& j) {
    sonica::SoundSettings s;
    if (!j.is_object()) return s;
    if (auto eq = j.find("eq"); eq != j.end() && eq->is_object()) {
        s.eqOn = flagOf(*eq, "on", false);
        if (auto b = eq->find("bands"); b != eq->end() && b->is_array()) {
            // 10, 15 or 31 bands at the standard frequencies and widths; anything else counts as 10 flat ones.
            const int n = static_cast<int>(b->size());
            const auto& counts = sonica::EqMath::bandCounts();
            if (std::find(counts.begin(), counts.end(), n) != counts.end()) {
                s.bands.assign(static_cast<size_t>(n), 0.f);
                for (int i = 0; i < n; i++)
                    s.bands[i] = (*b)[i].is_number() ? std::clamp((*b)[i].get<float>(), -12.f, 12.f) : 0.f;
                s.freqs = sonica::EqMath::defaultFreqsFor(n);
                s.qs.assign(static_cast<size_t>(n), sonica::EqMath::defaultQ(n));
            }
        }
        s.preamp = std::clamp(num(*eq, "preamp", 0.f), -12.f, 12.f);
        s.bass = std::clamp(num(*eq, "bass", 0.f), -12.f, 12.f);
        s.treble = std::clamp(num(*eq, "treble", 0.f), -12.f, 12.f);
    }
    s.autoHeadroom = flagOf(j, "preventClipping", true);
    if (auto c = j.find("correction"); c != j.end() && c->is_object() && flagOf(*c, "on", true))
        s.correction = autoeq::profileFrom(*c);
    s.mono = flagOf(j, "mono", false);
    s.balance = std::clamp(num(j, "balance", 0.f), -1.f, 1.f);
    s.width = std::clamp(num(j, "width", 1.f), 0.f, 2.f);
    s.crossfeed = flagOf(j, "crossfeed", false);
    return s;
}

#ifdef FIREFIN_MUSIC_PLAYER

namespace {

int64_t runtimeOf(const Json& song) {
    const auto it = song.find("runtimeMs");
    return it != song.end() && it->is_number() ? it->get<int64_t>() : 0;
}

/** A song's bytes for the decoder, read through the app's HTTP. */
class StreamReader : public sonica::ByteReader {
public:
    explicit StreamReader(std::unique_ptr<ByteStream> s) : s_(std::move(s)) {}
    int64_t read(uint8_t* buf, int n) override { return s_->read(buf, static_cast<size_t>(n)); }
    bool seek(int64_t offset) override { return s_->seek(offset); }
    int64_t size() const override { return s_->size(); }
    void abort() override { s_->cancel(); }

private:
    std::unique_ptr<ByteStream> s_;
};

/** The server's side of one song being played. */
struct Played {
    std::string accountId;
    std::string itemId;
    std::string mediaSourceId;
    std::string playSessionId;
    PlayMethod method = PlayMethod::DirectPlay;
    int64_t runtimeMs = 0;
};

using Clock = std::chrono::steady_clock;

} // namespace

struct MusicPlayer::Impl {
    Impl(MusicHost h, const std::string& output) : host(std::move(h)) {
        sonica::Player::Config c;
        c.nullBackend = output == "null";
        player = std::make_unique<sonica::Player>(c);
        player->setListener([this](const sonica::PlayerEvent& e) { onEvent(e); });
        ticker = std::thread([this] { tickLoop(); });
    }

    ~Impl() {
        {
            std::lock_guard<std::mutex> g(m);
            stopping = true;
        }
        tickCv.notify_all();
        if (ticker.joinable()) ticker.join();
        // Not under the lock: an event being delivered may be waiting for it.
        player->setListener(nullptr);
        player.reset();
    }

    MusicHost host;
    mutable std::mutex m;
    MusicQueue queue;
    MusicSettings settings;
    std::unique_ptr<sonica::Player> player;
    sonica::automix::StylePicker picker;
    // The change being planned (song playing > next) and the style picker as it was before it: planning the same
    // change again (a seek, a setting) picks from the same place, so "never three times running" counts changes.
    std::string plannedChange;
    sonica::automix::StylePicker pickerBefore;
    // Pick songs that mix: the queue entry whose next song was checked; the blend last shown (for music.state).
    std::string pickedFor;
    std::string blendShown;
    /** The engine has a song (playing or paused); false after the end or a stop. */
    bool loaded = false;
    /** Where to start when play is pressed with nothing loaded (a restored queue). */
    int64_t resumeAt = 0;
    std::map<std::string, Played> sessions;  // by queue entry
    /** Entries that played to their end (their stop report says the whole length). */
    std::map<std::string, bool> finished;

    // What the server was last told.
    std::string reportedEntry;
    std::string reportedQueue;  // the entries of the queue the server was last sent
    bool reportedPlaying = false;
    int64_t reportedPos = 0;
    Clock::time_point lastProgress{};
    std::string lastStateKey;
    bool lastBuffering = false;

    // The sleep timer: when to pause (or at the end of the song), and whether to fade out first.
    std::optional<Clock::time_point> sleepAt;
    bool sleepAtEnd = false;
    bool sleepFade = true;
    int sleepMinutes = 0;
    float vocals = 1.f;  // sing mode
    bool dj = false;
    std::string djSet;  // the DJ's set playing now
    bool ducked = false;
    int djSaid = 0;  // lines so far this set, to vary what's said
    // A DJ line being made in the PC voice in the background: for the song lined up next (made while the one before
    // plays), or for a song that has started.
    struct DjLine {
        std::string entryId, text;
        std::string voice, mood;  // the voice and mood it's made in
        std::mutex m;
        bool done = false;
        std::string wav;
        // Ready in the voice and mood chosen now (a line made before the voice changed isn't said).
        bool usable(const MusicSettings& s) const { return done && !wav.empty() && voice == s.djVoice && mood == s.djMood; }
    };
    std::shared_ptr<DjLine> djNext;
    // A line the PC voice hadn't finished when its song started: said when it's ready if that song is still playing
    // and it's before djLateUntil, else left out, so the DJ's voice never changes mid-session. (With the djFallback
    // setting the phone says such a line straight away instead.)
    std::shared_ptr<DjLine> djLate;
    Clock::time_point djLateUntil{};
    // Songs that failed to start in a row (the server down): after three the player pauses instead of racing
    // through the queue, and the DJ keeps quiet meanwhile. One line every 15 s at most.
    int failedInARow = 0;
    std::optional<Clock::time_point> lastDjLine;
    // Radio: asked once per song that's last in the queue.
    std::string radioFor;
    bool radioBusy = false;

    // Sing mode's vocals split on the PC (4-channel stems), by song id; asked for while singing.
    struct Stems {
        std::string url;
        Headers headers;
    };
    std::map<std::string, Stems> stemsReady;
    std::set<std::string> stemsGaveUp;      // songs the PC can't do
    std::set<std::string> stemsPlaying;     // queue entries playing their stems
    std::string stemsAsking;                // the song being asked about
    bool stemsAskingNext = false;
    bool stemsBusy = false;                 // a request is out
    bool stemsBroken = false;               // the stems wouldn't play on this phone: the on-phone filter from now on
    Clock::time_point stemsNextAsk{}, stemsStarted{};
    std::string singStatus;
    std::optional<Clock::time_point> seekStarted;  // until the sound comes back (for the log)
    bool seekSawBuffering = false;
    static constexpr int kFadeMs = 30000;

    bool stopping = false;
    std::condition_variable tickCv;
    std::thread ticker;

    // ---------------------------------------------------------------- (lock held)

    sonica::PlayerItem itemFor(const MusicQueue::Entry& e) {
        sonica::PlayerItem it;
        it.key = e.id;
        it.durationMs = runtimeOf(e.song);
        if (settings.leveling == "track")
            if (auto g = e.song.find("normalizationGain"); g != e.song.end() && g->is_number())
                it.gainDb = std::clamp(g->get<float>(), -24.f, 24.f);
        const std::string entryId = e.id;
        const std::string accountId = str(e.song, "accountId");
        const std::string itemId = str(e.song, "id");
        const int64_t runtime = it.durationMs;
        std::optional<std::string> radioUrl;
        if (auto u = e.song.find("streamUrl"); u != e.song.end() && u->is_string() && !u->get<std::string>().empty())
            radioUrl = u->get<std::string>();
        it.open = [this, entryId, accountId, itemId, runtime, radioUrl](int64_t startMs, std::string* error)
            -> std::unique_ptr<sonica::Decoder> {
            try {
                // An internet radio station: its own address, live (no server to ask, nothing to report).
                if (radioUrl) {
                    auto stream = host.openStream(*radioUrl, {});
                    if (!stream->open()) {
                        if (error) *error = stream->error();
                        return nullptr;
                    }
                    sonica::Decoder::Options o;
                    o.quickProbe = true;
                    return sonica::Decoder::open(std::make_unique<StreamReader>(std::move(stream)), o, error);
                }
                // Sing mode's PC vocals: the PC's 4-channel file instead of the song.
                std::optional<Stems> stems;
                {
                    std::lock_guard<std::mutex> g(m);
                    if (auto ready = stemsReady.find(itemId); ready != stemsReady.end() && vocals < 0.999f && !stemsBroken)
                        stems = ready->second;
                }
                if (stems) {
                    auto stream = host.openStream(stems->url, stems->headers);
                    std::unique_ptr<sonica::Decoder> d;
                    if (stream->open()) {
                        stream->fetchWhole(kWholeSongBytes);
                        sonica::Decoder::Options o;
                        o.startMs = startMs;
                        o.fastSeek = true;
                        o.quickProbe = true;
                        o.stems = true;
                        d = sonica::Decoder::open(std::make_unique<StreamReader>(std::move(stream)), o, error);
                    }
                    std::lock_guard<std::mutex> g(m);
                    if (d && d->channels() == 4) {
                        stemsPlaying.insert(entryId);
                        sessions[entryId] = Played{accountId, itemId, "", "", PlayMethod::DirectStream, runtime};
                        log::info("music", "Sing mode: playing " + itemId + " with the PC vocals");
                        return d;
                    }
                    // Back to the song itself, with the on-phone filter.
                    log::warn("music", "Sing mode: the PC vocals for " + itemId + " didn't play; using the on-phone filter");
                    stemsBroken = true;
                    stemsReady.erase(itemId);
                    singStatus = "Sing mode isn't available on this song (PC vocals didn't play on this phone)";
                    if (error) error->clear();
                }
                {
                    std::lock_guard<std::mutex> g(m);
                    stemsPlaying.erase(entryId);
                }
                const auto t0 = Clock::now();
                std::optional<PlaybackInfo> quick = host.quickStream ? host.quickStream(accountId, itemId) : std::nullopt;
                PlaybackInfo info = quick ? *quick : host.playbackInfo(accountId, itemId, 0);
                const auto t1 = Clock::now();
                {
                    std::lock_guard<std::mutex> g(m);
                    sessions[entryId] = Played{accountId, itemId, info.mediaSourceId, info.playSessionId,
                                               info.method, info.runtimeMs > 0 ? info.runtimeMs : runtime};
                }
                auto stream = host.openStream(info.url, info.headers);
                if (!stream->open()) {
                    if (error) *error = stream->error();
                    return nullptr;
                }
                // The whole song comes down in the background at full speed: seeks into it are then instant.
                stream->fetchWhole(kWholeSongBytes);
                const auto t2 = Clock::now();
                sonica::Decoder::Options o;
                o.startMs = startMs;
                // Over the network: seek by the file's index rather than reading through it (an MP3 resumed at
                // 1:37 would otherwise download everything before it first), and don't read megabytes to be sure
                // of the format.
                o.fastSeek = true;
                o.quickProbe = true;
                auto decoder = sonica::Decoder::open(std::make_unique<StreamReader>(std::move(stream)), o, error);
                const auto ms = [](Clock::time_point a, Clock::time_point b) {
                    return std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(b - a).count());
                };
                // Where the time to the first sound goes, for "songs are slow to start".
                log::info("music", "Opened " + itemId + ": " + (quick ? "address " : "server's answer ") + ms(t0, t1) +
                                       " ms, stream " + ms(t1, t2) + " ms, decoder " + ms(t2, Clock::now()) + " ms");
                return decoder;
            } catch (const std::exception& ex) {
                if (error) *error = ex.what();
                return nullptr;
            }
        };
        return it;
    }

    /** Hands the engine the song after the current one, and how to get there. */
    void setNextLocked() {
        const MusicQueue::Entry* cur = queue.current();
        const MusicQueue::Entry* next = queue.peekNext();
        if (!cur || !next || !loaded || sleepAtEnd) {
            player->setNext(std::nullopt);
            return;
        }
        // A song on repeat starts again gaplessly.
        if (queue.repeat() == MusicQueue::Repeat::One) {
            player->setNext(itemFor(*next), std::nullopt);
            if (dj) prepareDjLineLocked(*cur, *next);
            return;
        }
        const bool sameAlbum = !str(cur->song, "albumId").empty() && str(cur->song, "albumId") == str(next->song, "albumId");
        sonica::automix::Options o;
        // Blend inside an album: off keeps an album's songs as recorded, with Automix too (the DJ always blends).
        o.automix = settings.automix && (!sameAlbum || settings.crossfadeSameAlbum);
        o.crossfadeSec = settings.crossfadeSec;
        o.crossfadeSameAlbum = settings.crossfadeSameAlbum;
        o.style = settings.automixStyle;
        o.dj = dj;
        o.beats = settings.automixBeats;
        o.stretch = settings.automixStretch;
        // Live radio is never blended, in or out.
        const bool live = flagOf(cur->song, "radio", false) || flagOf(next->song, "radio", false);
        const sonica::PlayerStatus s = player->status();
        const int64_t pos = s.key == cur->id ? s.positionMs : 0;
        const int64_t dur = runtimeOf(cur->song);
        // The analyzer's beats, for blends on the beat.
        const auto beatOf = [&](const MusicQueue::Entry& e) -> std::optional<sonica::automix::Beat> {
            if (!host.beat || !settings.automix) return std::nullopt;
            auto b = host.beat(str(e.song, "accountId"), str(e.song, "id"));
            if (!b || b->period <= 0) return std::nullopt;
            return sonica::automix::Beat{b->period, b->phase, b->energy};
        };
        const std::string change = cur->id + ">" + next->id;
        if (change != plannedChange) {
            plannedChange = change;
            pickerBefore = picker;
        }
        sonica::automix::StylePicker pick = pickerBefore;
        auto plan = sonica::automix::plan(o, beatOf(*cur), beatOf(*next), pos, dur, sameAlbum, live, pick,
                                          runtimeOf(next->song));
        picker = pick;
        player->setNext(itemFor(*next), plan);
        if (dj) prepareDjLineLocked(*cur, *next);
    }

    /** Works out what the DJ will say as the next song starts, and has the PC voice make it meanwhile. */
    void prepareDjLineLocked(const MusicQueue::Entry& cur, const MusicQueue::Entry& next) {
        if (djNext && djNext->entryId == next.id) return;
        auto line = std::make_shared<DjLine>();
        line->entryId = next.id;
        line->text = djLine(&cur, next);
        djNext = line;
        if (settings.djVoice.empty() || !host.djVoice) {
            line->done = true;
            return;
        }
        makeDjLineLocked(line, str(next.song, "accountId"), djFacts(&cur, next), true);
    }

    /** Has the PC voice make the line in the background (the PC's writer saying it better first, when rewrite). */
    void makeDjLineLocked(const std::shared_ptr<DjLine>& line, const std::string& accountId, const Json& facts, bool rewrite) {
        line->voice = settings.djVoice;
        line->mood = settings.djMood;
        auto make = host.djVoice;
        auto write = rewrite ? host.djWrite : nullptr;
        auto warm = host.djWarm;
        const std::string draft = line->text;
        std::thread([line, make, write, warm, accountId, draft, facts] {
            // The voice loads on the PC while the writer works (the model takes longer to load than a line to write).
            if (warm && write) {
                try {
                    warm(accountId);
                } catch (const std::exception&) {
                }
            }
            // The PC's writer says it better when it can (and vouches for every fact); then the PC voice says it.
            std::string text = draft;
            if (write) {
                try {
                    text = write(accountId, draft, facts);
                    if (text.empty()) text = draft;
                } catch (const std::exception& e) {
                    log::warn("music", std::string("The PC couldn't write the DJ's line: ") + e.what());
                }
                std::lock_guard<std::mutex> g(line->m);
                line->text = text;
            }
            std::string wav;
            try {
                wav = make(accountId, text);
            } catch (const std::exception& e) {
                log::warn("music", std::string("The PC voice couldn't make the DJ's line: ") + e.what());
            }
            std::lock_guard<std::mutex> g(line->m);
            line->wav = wav;
            line->done = true;
        }).detach();
    }

    /**
     * The DJ says text as the song `entry` starts: in the phone's voice at once when there's no PC voice (or with
     * the djFallback setting), else made in the PC voice now and said when it's ready, within grace while that song
     * plays, and left out after that.
     */
    void sayAsItStartsLocked(const MusicQueue::Entry& entry, const std::string& text, std::chrono::seconds grace) {
        if (!dj || !host.emit || text.empty()) return;
        if (settings.djVoice.empty() || !host.djVoice || settings.djFallback) {
            lastDjLine = Clock::now();
            host.emit("music.dj.say", Json{{"text", text}, {"mood", settings.djMood}});
            return;
        }
        auto line = std::make_shared<DjLine>();
        line->entryId = entry.id;
        line->text = text;
        makeDjLineLocked(line, str(entry.song, "accountId"), Json::object(), false);
        djLate = line;
        djLateUntil = Clock::now() + grace;
    }

    /** A line said late once it's ready (from the player's tick). */
    void djLateTickLocked(bool playing) {
        if (!djLate) return;
        const MusicQueue::Entry* cur = queue.current();
        if (!dj || !cur || cur->id != djLate->entryId || Clock::now() > djLateUntil) {
            log::info("music", "The PC voice didn't make the DJ's line in time: left out, so the DJ keeps its voice");
            djLate.reset();
            return;
        }
        const auto line = djLate;  // kept while its lock is held
        std::lock_guard<std::mutex> lg(line->m);
        if (!line->done || !playing) return;
        if (line->usable(settings) && host.emit) {
            lastDjLine = Clock::now();
            host.emit("music.dj.say", Json{{"text", line->text}, {"mood", settings.djMood}, {"wav", line->wav}});
        } else {
            log::info("music", "The PC voice couldn't make the DJ's line: left out, so the DJ keeps its voice");
        }
        djLate.reset();
    }

    void startCurrentLocked(int64_t ms, bool autoPlay = true) {
        const MusicQueue::Entry* cur = queue.current();
        if (!cur) {
            player->stop();
            loaded = false;
            return;
        }
        finished.erase(cur->id);
        player->play(itemFor(*cur), ms, autoPlay);
        loaded = true;
        resumeAt = 0;
        setNextLocked();
    }

    void saveLocked(int64_t positionMs) {
        if (!host.saveQueue) return;
        Json saved = queue.save();
        saved["positionMs"] = positionMs;
        host.saveQueue(saved);
    }

    int64_t positionLocked() const {
        if (!loaded) return resumeAt;
        return player->positionMs();
    }

    Json stateLocked() const {
        const sonica::PlayerStatus s = player->status();
        const MusicQueue::Entry* cur = nullptr;
        if (loaded && !s.key.empty()) cur = queue.find(s.key);
        if (!cur) cur = queue.current();
        Json j{{"playing", loaded && s.playing},
               {"buffering", loaded && s.buffering},
               {"positionMs", cur && loaded && s.key == cur->id ? s.positionMs : (loaded ? 0 : resumeAt)},
               {"durationMs", cur ? (loaded && s.key == cur->id && s.durationMs > 0 ? s.durationMs : runtimeOf(cur->song)) : 0},
               {"index", queue.currentIndex()},
               {"count", static_cast<int64_t>(queue.size())},
               {"shuffle", queue.shuffle()},
               {"repeat", repeatId(queue.repeat())},
               {"volume", settings.volume},
               {"hasNext", queue.peekNext() != nullptr},
               {"format", s.format},
               {"output", s.output}};
        if (sleepAtEnd) {
            j["sleep"] = Json{{"endOfSong", true}};
        } else if (sleepAt) {
            const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(*sleepAt - Clock::now()).count();
            j["sleep"] = Json{{"minutes", sleepMinutes}, {"leftMs", std::max<int64_t>(0, left)}, {"fade", sleepFade}};
        } else {
            j["sleep"] = nullptr;
        }
        j["vocals"] = vocals;
        if (vocals < 0.999f && !singStatus.empty()) j["singStatus"] = singStatus;
        j["dj"] = dj;
        if (dj && !djSet.empty()) j["djSet"] = djSet;
        j["speed"] = settings.speed;
        j["pitch"] = settings.pitch;
        j["entryId"] = cur ? cur->id : std::string();
        j["song"] = cur ? cur->song : Json(nullptr);
        j["blend"] = s.blend ? blendJson(*s.blend) : Json(nullptr);
        return j;
    }

    /** A blend for the player screen: the two songs, how far through, the style, and the beats it's mixed on. */
    Json blendJson(const sonica::BlendState& b) const {
        const std::string name = sonica::automix::styleName(b.style);
        Json j{{"fromEntryId", b.fromKey},
               {"toEntryId", b.toKey},
               {"progress", b.progress},
               {"elapsedMs", static_cast<int64_t>(std::lround(b.progress * static_cast<double>(b.fadeMs)))},
               {"fadeMs", b.fadeMs},
               {"style", b.style},
               {"styleName", name},
               {"automix", b.automix},
               {"beatMatched", b.beatMatched},
               // What the player shows under the seek bar while it lasts.
               {"label", b.automix ? "Automix • " + name : std::string("Crossfade")}};
        if (const auto* e = queue.find(b.fromKey)) j["fromSongId"] = str(e->song, "id");
        if (const auto* e = queue.find(b.toKey)) j["toSongId"] = str(e->song, "id");
        if (b.beatMatched && b.beatMs > 0) {
            // The beat grid: the tempo they're mixed at, counted the way DJs do, and which beat of the blend it's on.
            const int beats = std::max(1, static_cast<int>(std::lround(static_cast<double>(b.fadeMs) / b.beatMs)));
            j["beatMs"] = b.beatMs;
            j["bpm"] = std::round(sonica::automix::djBpm(b.beatMs) * 10) / 10;
            j["beats"] = beats;
            j["beat"] = std::min(beats, static_cast<int>(b.progress * static_cast<float>(beats)) + 1);
            // How far the new song's tempo is nudged to match, in percent (it eases back to its own after).
            j["tempoPercent"] = std::round((static_cast<double>(b.ratio) - 1.0) * 1000) / 10;
        }
        return j;
    }

    void emitState() {
        if (host.emit) host.emit("music.state", stateLocked());
    }

    void emitQueue() {
        if (host.emit) host.emit("music.queue", queue.toJson());
    }

    // ---------------------------------------------------------------- the engine's events (its own thread)

    void onEvent(const sonica::PlayerEvent& e) {
        std::lock_guard<std::mutex> g(m);
        if (stopping) return;
        switch (e.type) {
        case sonica::PlayerEvent::Type::Advanced: {
            // The DJ introduces the song that's starting (and names the one that just played); not while songs are
            // failing, and not again within 15 s.
            const bool djQuiet = failedInARow > 0 || (lastDjLine && Clock::now() - *lastDjLine < std::chrono::seconds(15));
            if (dj && host.emit && djQuiet) djNext.reset();
            if (dj && host.emit && !djQuiet) {
                const MusicQueue::Entry* before = queue.current();
                const MusicQueue::Entry* now = queue.find(e.key);
                if (now) {
                    // The line made ahead in the PC voice. Not finished yet: said as soon as it is (within 20 s of the
                    // song starting), so the DJ always talks in the voice chosen; the phone's voice only with the
                    // djFallback setting.
                    const bool pc = !settings.djVoice.empty() && host.djVoice;
                    std::string text, wav;
                    std::shared_ptr<DjLine> pending;
                    if (djNext && djNext->entryId == e.key) {
                        std::lock_guard<std::mutex> lg(djNext->m);
                        text = djNext->text;
                        if (djNext->usable(settings)) wav = djNext->wav;
                        else if (pc && !djNext->done && djNext->voice == settings.djVoice && djNext->mood == settings.djMood)
                            pending = djNext;
                    } else {
                        text = djLine(before, *now);
                    }
                    djNext.reset();
                    if (pending) {
                        djLate = pending;
                        djLateUntil = Clock::now() + std::chrono::seconds(20);
                    } else if (!wav.empty() || !pc || settings.djFallback) {
                        if (pc && wav.empty()) log::info("music", "The PC voice wasn't ready in time: the phone says the DJ's line");
                        Json say{{"text", text}, {"mood", settings.djMood}};
                        if (!wav.empty()) say["wav"] = wav;
                        lastDjLine = Clock::now();
                        host.emit("music.dj.say", say);
                    } else {
                        // Not made for this song (the queue changed at the last moment), made in another voice, or the
                        // PC couldn't: made again now, said when it's ready.
                        sayAsItStartsLocked(*now, text, std::chrono::seconds(20));
                    }
                }
            }
            // The one before played to its end.
            if (!reportedEntry.empty() && reportedEntry != e.key) finished[reportedEntry] = true;
            queue.jump(e.key);
            setNextLocked();
            saveLocked(0);
            emitState();
            emitQueue();
            break;
        }
        case sonica::PlayerEvent::Type::Ended:
            if (!reportedEntry.empty()) finished[reportedEntry] = true;
            loaded = false;
            resumeAt = 0;
            if (sleepAtEnd) {
                // The sleep timer stopped it after this song: Play carries on with the next one.
                sleepAtEnd = false;
                if (queue.peekNext()) queue.advance();
                emitQueue();
            }
            saveLocked(0);
            emitState();
            break;
        case sonica::PlayerEvent::Type::Error:
            log::warn("music", "Couldn't play " + e.key + ": " + e.message);
            if (++failedInARow >= 3) {
                // Every song failing (the server down or unreachable): stop here rather than skip through them all.
                log::warn("music", "Three songs in a row couldn't play: paused");
                failedInARow = 0;
                player->pause();
                saveLocked(player->positionMs());
                if (host.emit)
                    host.emit("music.error", Json{{"entryId", e.key},
                                                  {"message", "Songs aren't playing (" + e.message + "). Paused; press play to try again."}});
                emitState();
            } else if (host.emit) {
                host.emit("music.error", Json{{"entryId", e.key}, {"message", e.message}});
            }
            break;
        }
        tickCv.notify_all();
    }

    // ---------------------------------------------------------------- the ticker

    using Job = std::function<void()>;

    // The queue around an entry in play order, as (item id, entry id): the songs from the same server, up to 100, so
    // another device can carry it on from there.
    std::vector<std::pair<std::string, std::string>> queueAroundLocked(const std::string& entry,
                                                                       const std::string& accountId) const {
        std::vector<std::pair<std::string, std::string>> out;
        const auto order = queue.order();
        int at = -1;
        for (size_t i = 0; i < order.size(); i++)
            if (order[i]->id == entry) at = static_cast<int>(i);
        if (at < 0) return out;
        const int from = std::max(0, at - 10), to = std::min(static_cast<int>(order.size()), at + 90);
        for (int i = from; i < to; i++) {
            const Json& s = order[static_cast<size_t>(i)]->song;
            if (str(s, "accountId") != accountId || s.contains("streamUrl") || str(s, "id").empty()) continue;
            out.emplace_back(str(s, "id"), order[static_cast<size_t>(i)]->id);
        }
        return out;
    }

    Job reportJob(const std::string& entry, const Played& p, PlaybackReport::Event ev, int64_t pos, bool paused) {
        PlaybackReport r;
        r.event = ev;
        r.itemId = p.itemId;
        r.mediaSourceId = p.mediaSourceId;
        r.playSessionId = p.playSessionId;
        r.method = p.method;
        r.positionMs = pos;
        r.paused = paused;
        r.audioOnly = true;
        if (ev != PlaybackReport::Event::Stop) {
            r.volume = static_cast<int>(std::lround(std::clamp(settings.volume, 0.f, 1.f) * 100));
            r.entryId = entry;
            r.shuffle = queue.shuffle();
            r.repeat = repeatId(queue.repeat());
            // The queue goes with the start of each song and whenever it changed since.
            auto around = queueAroundLocked(entry, p.accountId);
            std::string sig;
            for (const auto& q : around) sig += q.second + ",";
            if (ev == PlaybackReport::Event::Start || sig != reportedQueue) {
                reportedQueue = sig;
                r.queue = std::move(around);
            }
        }
        const std::string accountId = p.accountId;
        return [this, accountId, r] {
            try {
                if (host.report) host.report(accountId, r);
            } catch (const std::exception& ex) {
                log::warn("music", std::string("Couldn't tell the server what's playing: ") + ex.what());
            }
        };
    }

    /** What the DJ says as a song starts: varied, short, naming the song and who it's by. */
    std::string djLine(const MusicQueue::Entry* before, const MusicQueue::Entry& now) {
        const auto artistOf = [](const Json& s) {
            std::string a = str(s, "albumArtist");
            if (a.empty())
                for (const auto& x : s.value("artists", Json::array())) {
                    a = x.value("name", std::string());
                    break;
                }
            return a;
        };
        const std::string title = str(now.song, "name"), artist = artistOf(now.song);
        const std::string prevTitle = before ? str(before->song, "name") : "", prevArtist = before ? artistOf(before->song) : "";
        const int n = djSaid++;
        // Three ways to say it in each mood: an intro, after the one before, and a quick one. {T} the song, {A} who
        // it's by, {P} the one before.
        static const std::map<std::string, std::array<const char*, 3>> kLines = {
            {"normal", {"This is {T}, by {A}.", "That was {P}. Here's {T} by {A}.", "Next up, {A}, with {T}."}},
            {"hype", {"Turn it up! This is {T} by {A}!", "That was {P}! Keep that energy going, here's {T} by {A}!",
                      "Let's go! {A}, with {T}!"}},
            {"chill", {"Easy does it. This is {T}, by {A}.", "That was {P}. Stay comfy, here's {T} by {A}.",
                       "Nice and slow now. {A}, with {T}."}},
            {"sassy", {"Oh, you're going to thank me for this one. {T}, by {A}.",
                       "That was {P}. You're welcome. Now, {T} by {A}.", "Try to keep up. {A}, with {T}."}},
            {"angry", {"Fine. Here's {T} by {A}. Happy now?", "That was {P}. Moving on. {T}, by {A}.",
                       "Don't make me say it twice. {A}. {T}. Go."}},
            {"sad", {"This one hits a little close to home. {T}, by {A}.", "That was {P}. Here's {T} by {A}. Sigh.",
                     "Grab a blanket. {A}, with {T}."}},
            {"funny", {"Warning: this next song may cause sudden dancing. {T}, by {A}.",
                       "That was {P}. Somehow it gets better. {T} by {A}.",
                       "Next up, {A}, with {T}. Stretch first, I'm serious."}},
        };
        const auto it = kLines.find(settings.djMood);
        const auto& set = it == kLines.end() ? kLines.at("normal") : it->second;
        std::string line = !prevTitle.empty() && n % 3 == 1 ? set[1] : n % 3 == 2 ? set[2] : set[0];
        const auto put = [&line](const std::string& key, const std::string& value) {
            for (size_t at = line.find(key); at != std::string::npos; at = line.find(key, at + value.size()))
                line.replace(at, key.size(), value);
        };
        put("{P}", prevTitle + " by " + prevArtist);
        put("{T}", title);
        put("{A}", artist);
        return line;
    }

    /** What the PC's writer may use to say the line better: only facts, so it can't make anything up. */
    Json djFacts(const MusicQueue::Entry* before, const MusicQueue::Entry& now) const {
        const auto artistOf = [](const Json& s) {
            std::string a = str(s, "albumArtist");
            if (a.empty())
                for (const auto& x : s.value("artists", Json::array())) {
                    a = x.value("name", std::string());
                    break;
                }
            return a;
        };
        Json next{{"title", str(now.song, "name")}, {"artist", artistOf(now.song)}};
        if (const auto y = now.song.find("year"); y != now.song.end() && y->is_number() && y->get<int>() > 0)
            next["released_in"] = y->get<int>();
        Json facts{{"this_line_is", before ? "a quick comment between two songs in a set" : "the opening line of a new set"},
                   {"mood", settings.djMood},
                   {"next", next}};
        if (before) facts["just_played"] = Json{{"title", str(before->song, "name")}, {"artist", artistOf(before->song)}};
        return facts;
    }

    /** The sleep timer's fade and pause. */
    void sleepTickLocked() {
        if (!sleepAt) return;
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(*sleepAt - Clock::now()).count();
        if (left <= 0) {
            sleepAt.reset();
            if (loaded) {
                player->pause();
                saveLocked(player->positionMs());
            }
            player->setVolume(settings.volume);
            emitState();
            return;
        }
        if (sleepFade && left < kFadeMs) player->setVolume(settings.volume * static_cast<float>(left) / kFadeMs);
    }

    /** Shuffled songs in an order that mixes, when Automix picks the songs (the analyzer's tempos). */
    void arrangeLocked() {
        if (!settings.automix || !settings.automixOrder || !queue.shuffle() || !host.beat || queue.size() > 5000) return;
        queue.arrange([this](const Json& song) { return tempoOf(host.beat, song); });
    }

    /** A song's tempo from the analyzer's beat, folded into 85–170 BPM, or nothing when it hasn't been measured. */
    static std::optional<double> tempoOf(const decltype(MusicHost::beat)& beat, const Json& song) {
        if (!beat) return std::nullopt;
        const auto b = beat(str(song, "accountId"), str(song, "id"));
        return b ? sonica::automix::bpmOfPeriod(b->period) : std::nullopt;
    }

    /**
     * Pick songs that mix, in a playlist (not shuffled, not the DJ's set): when the next song won't blend with this
     * one, the best-blending song from the next dozen moves up to play next. Once per song, early. An album played
     * through stays in order; shuffles and radio are already in mixing order. True when the queue changed.
     */
    bool pickNextLocked(const sonica::PlayerStatus& s) {
        const MusicQueue::Entry* cur = queue.current();
        if (!cur || !loaded || s.key != cur->id || pickedFor == cur->id) return false;
        const int64_t dur = runtimeOf(cur->song);
        if (dur <= 0 || s.positionMs >= dur - 45000) return false;
        pickedFor = cur->id;
        if (!settings.automix || !settings.automixOrder || queue.shuffle() || dj || !host.beat ||
            queue.repeat() == MusicQueue::Repeat::One)
            return false;
        const std::vector<const MusicQueue::Entry*> order = queue.order();
        const int at = queue.currentIndex();
        const int n = static_cast<int>(order.size());
        if (at < 0 || at + 2 >= n) return false;
        const int end = std::min(n, at + 13);
        std::set<std::string> albums{str(cur->song, "albumId")};
        for (int i = at + 1; i < end; i++) albums.insert(str(order[static_cast<size_t>(i)]->song, "albumId"));
        if (albums.size() <= 1) return false;
        const auto a = tempoOf(host.beat, cur->song);
        if (!a) return false;
        const double reach = sonica::automix::reach(settings.automixStretch);
        if (const auto b = tempoOf(host.beat, order[static_cast<size_t>(at) + 1]->song); b && sonica::automix::distance(*a, *b) <= reach)
            return false;
        int best = -1;
        double bestDistance = 0;
        for (int i = at + 2; i < end; i++) {
            const auto b = tempoOf(host.beat, order[static_cast<size_t>(i)]->song);
            if (!b) continue;
            const double d = sonica::automix::distance(*a, *b);
            if (d <= reach && (best < 0 || d < bestDistance)) bestDistance = d, best = i;
        }
        if (best < 0 || !queue.move(best, at + 1)) return false;
        char apart[16];
        std::snprintf(apart, sizeof apart, "%.1f", bestDistance * 100);
        log::info("music", "Automix: the next song swapped for one that blends (from " + std::to_string(best - at) +
                               " ahead, " + apart + "% tempo apart)");
        return true;
    }

    /** Radio's songs in an order that mixes, from the song playing (Pick songs that mix). */
    static std::vector<Json> tempoOrder(std::vector<Json> songs, const Json& playing, const decltype(MusicHost::beat)& beat) {
        if (songs.size() < 2 || !beat) return songs;
        std::vector<std::string> keys{"playing"};
        for (size_t i = 0; i < songs.size(); i++) keys.push_back(std::to_string(i));
        std::mt19937 rnd(std::random_device{}());
        const auto order = sonica::automix::order(keys, [&](const std::string& k) {
            return tempoOf(beat, k == "playing" ? playing : songs[std::stoul(k)]);
        }, std::string("playing"), rnd);
        std::vector<Json> out;
        for (const auto& k : order)
            if (k != "playing") out.push_back(std::move(songs[std::stoul(k)]));
        return out;
    }

    /** Radio: as the last song in the queue plays, more songs in the chosen mode (off the lock). */
    Job radioTickLocked() {
        if (settings.radioMode == "off" || !host.radioMore || radioBusy || !loaded || dj) return {};
        if (queue.repeat() != MusicQueue::Repeat::Off) return {};
        const MusicQueue::Entry* cur = queue.current();
        if (!cur || queue.peekNext() || radioFor == cur->id) return {};
        radioFor = cur->id;
        radioBusy = true;
        std::vector<std::string> original, inQueue;
        for (const auto* e : queue.order()) {
            inQueue.push_back(str(e->song, "id"));
            if (!flagOf(e->song, "fromRadio", false)) original.push_back(inQueue.back());
        }
        const std::string accountId = str(cur->song, "accountId"), current = str(cur->song, "id"), mode = settings.radioMode;
        auto more = host.radioMore;
        // Automix's Pick songs that mix: radio's songs in tempo order from the one playing (whole albums stay in order).
        const bool mix = settings.automix && settings.automixOrder && mode != "album";
        const Json playing = cur->song;
        return [this, more, accountId, mode, original, inQueue, current, mix, playing] {
            std::vector<Json> songs;
            try {
                songs = more(accountId, mode, original, inQueue, current);
                for (auto& s : songs) s["fromRadio"] = true;
                if (mix) songs = tempoOrder(std::move(songs), playing, host.beat);
            } catch (const std::exception& e) {
                log::warn("music", std::string("Radio couldn't find more songs: ") + e.what());
            }
            std::lock_guard<std::mutex> g(m);
            radioBusy = false;
            if (songs.empty()) return;
            queue.add(std::move(songs), false);
            setNextLocked();
            saveLocked(positionLocked());
            emitQueue();
            emitState();
        };
    }

    std::vector<Job> tickLocked() {
        sleepTickLocked();
        if (seekStarted) {
            const sonica::PlayerStatus st = player->status();
            if (st.buffering) seekSawBuffering = true;
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - *seekStarted).count();
            if ((!st.buffering && (seekSawBuffering || ms >= 100)) || ms > 20000 || !st.playing) {
                if (st.playing) log::info("music", "Seek: sound again after " + std::to_string(ms) + " ms");
                seekStarted.reset();
            }
        }
        std::vector<Job> jobs;
        const sonica::PlayerStatus s = player->status();
        if (failedInARow && loaded && s.playing && !s.buffering && s.positionMs > 1500) failedInARow = 0;
        djLateTickLocked(loaded && s.playing);
        const std::string audible = loaded ? s.key : std::string();
        const auto now = Clock::now();
        if (audible != reportedEntry) {
            if (!reportedEntry.empty()) {
                const auto it = sessions.find(reportedEntry);
                if (it != sessions.end()) {
                    const bool done = finished.count(reportedEntry) > 0;
                    jobs.push_back(reportJob(it->first, it->second, PlaybackReport::Event::Stop,
                                             done && it->second.runtimeMs > 0 ? it->second.runtimeMs : reportedPos,
                                             false));
                    if (host.listened) {
                        const std::string account = it->second.accountId, item = it->second.itemId;
                        const int64_t heard = done && it->second.runtimeMs > 0 ? it->second.runtimeMs : reportedPos;
                        const int64_t length = it->second.runtimeMs;
                        jobs.push_back([this, account, item, heard, length, done] {
                            try {
                                host.listened(account, item, heard, length, done);
                            } catch (const std::exception& ex) {
                                log::warn("music", std::string("Couldn't log the listen: ") + ex.what());
                            }
                        });
                    }
                    if (done && host.played) {
                        const std::string account = it->second.accountId, item = it->second.itemId;
                        jobs.push_back([this, account, item] {
                            try {
                                host.played(account, item);
                            } catch (const std::exception& ex) {
                                log::warn("music", std::string("Couldn't count the play: ") + ex.what());
                            }
                        });
                    }
                }
                finished.erase(reportedEntry);
            }
            reportedEntry.clear();
            if (!audible.empty()) {
                const auto it = sessions.find(audible);
                // Told once the song has started and the server's session for it is known.
                if (it != sessions.end() && s.playing && !s.buffering) {
                    reportedEntry = audible;
                    reportedPlaying = true;
                    reportedPos = s.positionMs;
                    lastProgress = now;
                    jobs.push_back(reportJob(it->first, it->second, PlaybackReport::Event::Start, s.positionMs, false));
                }
            }
        } else if (!reportedEntry.empty()) {
            const auto it = sessions.find(reportedEntry);
            if (it != sessions.end()) {
                if (s.playing != reportedPlaying) {
                    reportedPlaying = s.playing;
                    lastProgress = now;
                    jobs.push_back(reportJob(it->first, it->second,
                                             s.playing ? PlaybackReport::Event::Unpause : PlaybackReport::Event::Pause,
                                             s.positionMs, !s.playing));
                } else if (s.playing && now - lastProgress >= std::chrono::seconds(10)) {
                    lastProgress = now;
                    jobs.push_back(reportJob(it->first, it->second, PlaybackReport::Event::Progress, s.positionMs, false));
                }
            }
            reportedPos = s.positionMs;
        }
        // Old sessions (songs long gone) are forgotten.
        for (auto it = sessions.begin(); it != sessions.end();) {
            if (it->first != reportedEntry && it->first != audible && !queue.find(it->first))
                it = sessions.erase(it);
            else
                ++it;
        }
        if (loaded && s.buffering != lastBuffering) {
            lastBuffering = s.buffering;
            emitState();
        }
        // A blend starting or ending: the player screen hears straight away (it runs the blend's clock itself).
        const std::string blending = s.blend ? s.blend->toKey : std::string();
        if (blending != blendShown) {
            blendShown = blending;
            emitState();
        }
        if (pickNextLocked(s)) {
            setNextLocked();
            saveLocked(s.positionMs);
            emitQueue();
            emitState();
        }
        if (auto j = stemsTickLocked(now)) jobs.push_back(std::move(j));
        if (auto j = radioTickLocked()) jobs.push_back(std::move(j));
        return jobs;
    }

    /**
     * Sing mode's PC vocals: while singing, asks the PC for the playing song's stems (then the next song's), every
     * two seconds while it works, for up to four minutes; once ready, the song carries on from the same spot with
     * them. Until then, and when the PC is off, the on-phone filter does it.
     */
    Job stemsTickLocked(Clock::time_point now) {
        const MusicQueue::Entry* cur = queue.current();
        if (vocals >= 0.999f || !cur || !loaded || !host.stems || stemsBusy) return {};
        if (cur->song.contains("streamUrl")) return {};  // radio
        const std::string curId = str(cur->song, "id");
        // Ready: swap it in where the song is.
        if (stemsReady.count(curId) && !stemsPlaying.count(cur->id) && !stemsBroken) {
            const sonica::PlayerStatus st = player->status();
            log::info("music", "Sing mode: the PC vocals are ready for " + curId);
            startCurrentLocked(st.key == cur->id ? st.positionMs : 0, st.playing);
            setNextLocked();
            singStatus = "PC vocals ✓";
            emitState();
            return {};
        }
        if (stemsBroken) return {};
        // What to ask about: the playing song, else the next one ahead of time.
        std::string want;
        bool soon = false;
        if (!stemsReady.count(curId) && !stemsGaveUp.count(curId)) want = curId;
        else if (const MusicQueue::Entry* next = queue.peekNext()) {
            const std::string nextId = str(next->song, "id");
            if (!next->song.contains("streamUrl") && !stemsReady.count(nextId) && !stemsGaveUp.count(nextId)) want = nextId, soon = true;
        }
        if (want.empty() || now < stemsNextAsk) return {};
        if (want != stemsAsking) {
            stemsAsking = want;
            stemsAskingNext = soon;
            stemsStarted = now;
            if (!soon) singStatus = "Getting this song ready for Sing mode… about 30 seconds";
        }
        if (now - stemsStarted > std::chrono::minutes(4)) {
            stemsGaveUp.insert(want);
            if (!soon) singStatus = "Basic vocal filter (PC vocals took too long for this song)";
            emitState();
            return {};
        }
        stemsBusy = true;
        const std::string accountId = str(soon ? queue.peekNext()->song : cur->song, "accountId");
        return [this, accountId, want, soon] {
            Json r;
            try {
                r = host.stems(accountId, want, soon);
            } catch (const std::exception& e) {
                r = Json{{"state", "error"}, {"why", e.what()}};
            }
            std::lock_guard<std::mutex> g(m);
            stemsBusy = false;
            stemsNextAsk = Clock::now() + std::chrono::seconds(2);
            const std::string state = r.value("state", std::string("error"));
            if (state == "done" && !r.value("url", std::string()).empty()) {
                Stems st;
                st.url = r.value("url", std::string());
                for (const auto& h : r.value("headers", Json::array()))
                    if (h.is_array() && h.size() == 2) st.headers.emplace_back(h[0].get<std::string>(), h[1].get<std::string>());
                stemsReady[want] = std::move(st);
                stemsNextAsk = Clock::now();
            } else if (state == "error") {
                stemsGaveUp.insert(want);
                if (!soon) singStatus = r.value("why", std::string()).find("isn't answering") != std::string::npos
                                            ? "Sing mode needs your PC (it isn't reachable)"
                                            : "Basic vocal filter (PC vocals unavailable for this song)";
                // A PC that's off: don't ask about the next songs for a few minutes either.
                if (r.value("down", false)) stemsNextAsk = Clock::now() + std::chrono::minutes(5);
            } else if (!soon) {
                const int pct = static_cast<int>(r.value("progress", 0.0) * 100);
                singStatus = "Getting this song ready for Sing mode… " + std::to_string(std::clamp(pct, 0, 99)) + "%";
            }
            emitState();
            tickCv.notify_all();
        };
    }

    void tickLoop() {
        std::unique_lock<std::mutex> lk(m);
        while (!stopping) {
            tickCv.wait_for(lk, std::chrono::milliseconds(seekStarted ? 50 : sleepAt ? 200 : 500));
            if (stopping) break;
            std::vector<Job> jobs = tickLocked();
            if (jobs.empty()) continue;
            lk.unlock();
            for (auto& j : jobs) j();
            lk.lock();
        }
    }
};

MusicPlayer::MusicPlayer(MusicHost host, const std::string& output)
    : impl_(std::make_unique<Impl>(std::move(host), output)) {}

MusicPlayer::~MusicPlayer() = default;

bool MusicPlayer::available() { return true; }

void MusicPlayer::restore(const Json& saved) {
    std::lock_guard<std::mutex> g(impl_->m);
    impl_->queue.load(saved);
    impl_->resumeAt = saved.is_object() ? saved.value("positionMs", int64_t{0}) : 0;
}

void MusicPlayer::play(std::vector<Json> songs, int start, bool shuffle, int64_t startMs) {
    Impl& i = *impl_;
    std::lock_guard<std::mutex> g(i.m);
    i.queue.set(std::move(songs), start, shuffle);
    i.arrangeLocked();
    i.radioFor.clear();
    startMs = std::max<int64_t>(0, startMs);
    i.startCurrentLocked(startMs);
    i.saveLocked(startMs);
    i.emitQueue();
    i.emitState();
}

void MusicPlayer::pause() {
    Impl& i = *impl_;
    std::lock_guard<std::mutex> g(i.m);
    if (!i.loaded) return;
    i.player->pause();
    i.saveLocked(i.player->positionMs());
    i.emitState();
    i.tickCv.notify_all();
}

void MusicPlayer::resume() {
    Impl& i = *impl_;
    std::lock_guard<std::mutex> g(i.m);
    if (i.loaded)
        i.player->resume();
    else
        i.startCurrentLocked(i.resumeAt);
    i.emitState();
    i.tickCv.notify_all();
}

void MusicPlayer::toggle() {
    bool playing;
    {
        std::lock_guard<std::mutex> g(impl_->m);
        playing = impl_->loaded && impl_->player->isPlaying();
    }
    if (playing)
        pause();
    else
        resume();
}

void MusicPlayer::next() {
    Impl& i = *impl_;
    std::lock_guard<std::mutex> g(i.m);
    // Repeat-one still skips to the next song when asked.
    const auto repeat = i.queue.repeat();
    if (repeat == MusicQueue::Repeat::One) i.queue.setRepeat(MusicQueue::Repeat::All);
    const bool moved = i.queue.advance();
    i.queue.setRepeat(repeat);
    if (!moved) return;
    i.startCurrentLocked(0);
    i.saveLocked(0);
    i.emitState();
    i.emitQueue();
}

void MusicPlayer::previous() {
    Impl& i = *impl_;
    std::lock_guard<std::mutex> g(i.m);
    // Past the first few seconds, back to the start of the song; else the song before.
    if (i.positionLocked() > 3000 || !i.queue.back()) {
        if (i.loaded)
            i.player->seek(0);
        else
            i.resumeAt = 0;
    } else {
        i.startCurrentLocked(0);
        i.saveLocked(0);
        i.emitQueue();
    }
    i.emitState();
}

void MusicPlayer::seek(int64_t ms) {
    {
        std::lock_guard<std::mutex> g(impl_->m);
        impl_->seekStarted = Clock::now();
        impl_->seekSawBuffering = false;
        impl_->tickCv.notify_all();
    }
    Impl& i = *impl_;
    std::lock_guard<std::mutex> g(i.m);
    if (i.loaded) {
        i.player->seek(std::max<int64_t>(0, ms));
        i.setNextLocked();
    } else {
        i.resumeAt = std::max<int64_t>(0, ms);
    }
    i.emitState();
}

void MusicPlayer::stop() {
    Impl& i = *impl_;
    std::lock_guard<std::mutex> g(i.m);
    if (i.loaded) i.saveLocked(i.player->positionMs());
    i.player->stop();
    i.loaded = false;
    i.emitState();
    i.tickCv.notify_all();
}

bool MusicPlayer::jump(const std::string& entryId) {
    Impl& i = *impl_;
    std::lock_guard<std::mutex> g(i.m);
    if (!i.queue.jump(entryId)) return false;
    i.startCurrentLocked(0);
    i.saveLocked(0);
    i.emitState();
    i.emitQueue();
    return true;
}

void MusicPlayer::add(std::vector<Json> songs, bool next) {
    Impl& i = *impl_;
    std::lock_guard<std::mutex> g(i.m);
    const bool wasEmpty = i.queue.empty();
    i.queue.add(std::move(songs), next);
    if (wasEmpty && !i.queue.empty()) {
        // Adding to an empty queue starts it.
        i.startCurrentLocked(0);
        i.emitState();
    } else {
        i.setNextLocked();
    }
    i.saveLocked(i.positionLocked());
    i.emitQueue();
}

bool MusicPlayer::move(int from, int to) {
    Impl& i = *impl_;
    std::lock_guard<std::mutex> g(i.m);
    if (!i.queue.move(from, to)) return false;
    i.setNextLocked();
    i.saveLocked(i.positionLocked());
    i.emitQueue();
    i.emitState();
    return true;
}

bool MusicPlayer::remove(const std::string& entryId) {
    Impl& i = *impl_;
    std::lock_guard<std::mutex> g(i.m);
    const MusicQueue::Entry* cur = i.queue.current();
    const bool wasCurrent = cur && cur->id == entryId;
    const bool wasPlaying = i.loaded && i.player->isPlaying();
    if (!i.queue.remove(entryId)) return false;
    if (wasCurrent) {
        if (i.queue.empty()) {
            i.player->stop();
            i.loaded = false;
        } else if (i.loaded) {
            i.startCurrentLocked(0, wasPlaying);
        } else {
            i.resumeAt = 0;
        }
        i.emitState();
    } else {
        i.setNextLocked();
    }
    i.saveLocked(i.positionLocked());
    i.emitQueue();
    return true;
}

void MusicPlayer::clearQueue() {
    Impl& i = *impl_;
    std::lock_guard<std::mutex> g(i.m);
    // Everything but the song playing.
    const MusicQueue::Entry* cur = i.queue.current();
    const std::string keep = cur ? cur->id : std::string();
    std::vector<std::string> drop;
    for (const auto* e : i.queue.order())
        if (e->id != keep) drop.push_back(e->id);
    for (const auto& id : drop) i.queue.remove(id);
    i.setNextLocked();
    i.saveLocked(i.positionLocked());
    i.emitQueue();
    i.emitState();
}

void MusicPlayer::setShuffle(bool on) {
    Impl& i = *impl_;
    std::lock_guard<std::mutex> g(i.m);
    i.queue.setShuffle(on);
    if (on) i.arrangeLocked();
    i.setNextLocked();
    i.saveLocked(i.positionLocked());
    i.emitQueue();
    i.emitState();
}

void MusicPlayer::setRepeat(MusicQueue::Repeat repeat) {
    Impl& i = *impl_;
    std::lock_guard<std::mutex> g(i.m);
    i.queue.setRepeat(repeat);
    i.setNextLocked();
    i.saveLocked(i.positionLocked());
    i.emitState();
}

void MusicPlayer::setSettings(const MusicSettings& settings) {
    Impl& i = *impl_;
    std::lock_guard<std::mutex> g(i.m);
    const bool wasPicking = i.settings.automix && i.settings.automixOrder;
    // Another voice or mood: lines made in the old one aren't said (the next is made again below).
    if (settings.djVoice != i.settings.djVoice || settings.djMood != i.settings.djMood) {
        i.djNext.reset();
        i.djLate.reset();
    }
    i.settings = settings;
    // Pick songs that mix turned on while shuffled: the songs still to come go in an order that mixes.
    if (!wasPicking && settings.automix && settings.automixOrder && i.queue.shuffle()) {
        i.arrangeLocked();
        i.saveLocked(i.positionLocked());
        i.emitQueue();
    }
    i.player->setVolume(settings.volume);
    i.player->setSound(soundFrom(settings.sound));
    i.player->setPlayback(settings.speed, settings.pitch, settings.skipSilence);
    i.setNextLocked();
    i.emitState();
}

std::vector<float> MusicPlayer::spectrum(int bands) const { return impl_->player->spectrum(bands); }

std::vector<float> MusicPlayer::levels(int bands) const { return impl_->player->levels(bands); }

std::unique_ptr<sonica::Decoder> MusicPlayer::openSong(const Json& song, std::string* error) {
    Impl& i = *impl_;
    try {
        if (flagOf(song, "radio", false)) {
            if (error) *error = "Live radio can't go on a deck";
            return nullptr;
        }
        std::unique_ptr<ByteStream> stream;
        if (const std::string url = str(song, "streamUrl"); !url.empty()) {
            stream = i.host.openStream(url, {});
        } else {
            const std::string accountId = str(song, "accountId");
            const std::string itemId = str(song, "id");
            std::optional<PlaybackInfo> quick = i.host.quickStream ? i.host.quickStream(accountId, itemId) : std::nullopt;
            const PlaybackInfo info = quick ? *quick : i.host.playbackInfo(accountId, itemId, 0);
            stream = i.host.openStream(info.url, info.headers);
        }
        if (!stream || !stream->open()) {
            if (error) *error = stream ? stream->error() : "This song isn't available to load";
            return nullptr;
        }
        // The deck reads it all from the start: the whole file comes down at full speed.
        stream->fetchWhole(kWholeSongBytes);
        sonica::Decoder::Options o;
        o.quickProbe = true;
        return sonica::Decoder::open(std::make_unique<StreamReader>(std::move(stream)), o, error);
    } catch (const std::exception& ex) {
        if (error) *error = ex.what();
        return nullptr;
    }
}

void MusicPlayer::setExternal(std::function<void(float* out, int frames, int rate)> render) {
    impl_->player->setExternal(std::move(render));
}

void MusicPlayer::setDj(bool on) {
    Impl& i = *impl_;
    std::lock_guard<std::mutex> g(i.m);
    i.dj = on;
    i.djSaid = 0;
    if (!on) {
        i.djSet.clear();
        i.djLate.reset();
    }
    i.setNextLocked();
    i.emitState();
}

void MusicPlayer::djOpen(const std::string& text) {
    Impl& i = *impl_;
    std::lock_guard<std::mutex> g(i.m);
    // The first song may start before the PC voice has loaded (up to a minute from cold): the hello waits for it.
    if (const MusicQueue::Entry* cur = i.queue.current()) i.sayAsItStartsLocked(*cur, text, std::chrono::seconds(60));
}

void MusicPlayer::setDjSet(const std::string& title) {
    Impl& i = *impl_;
    std::lock_guard<std::mutex> g(i.m);
    i.djSet = title;
    i.emitState();
}

void MusicPlayer::djSwitch(std::vector<Json> songs, const std::string& set, Json say) {
    Impl& i = *impl_;
    std::lock_guard<std::mutex> g(i.m);
    if (songs.empty()) return;
    i.djSet = set;
    // What was coming up goes; the new set follows the song playing and starts now (playing even if paused).
    std::vector<std::string> drop;
    bool after = false;
    const MusicQueue::Entry* cur = i.queue.current();
    for (const auto* e : i.queue.order()) {
        if (after) drop.push_back(e->id);
        if (cur && e->id == cur->id) after = true;
    }
    for (const auto& id : drop) i.queue.remove(id);
    if (!cur) {
        i.queue.set(std::move(songs), 0, false);
    } else {
        i.queue.add(std::move(songs), true);
        const auto repeat = i.queue.repeat();
        if (repeat == MusicQueue::Repeat::One) i.queue.setRepeat(MusicQueue::Repeat::All);
        i.queue.advance();
        i.queue.setRepeat(repeat);
    }
    i.radioFor.clear();
    i.djNext.reset();
    i.djLate.reset();
    i.startCurrentLocked(0);
    i.saveLocked(0);
    const std::string text = say.value("text", std::string());
    if (i.dj && i.host.emit && !text.empty()) {
        if (!say.value("wav", std::string()).empty()) {
            i.lastDjLine = Clock::now();
            i.host.emit("music.dj.say", say);
        } else if (const MusicQueue::Entry* now = i.queue.current()) {
            // Not made ahead in the PC voice: made now and said when ready (or the phone's voice, as set).
            i.sayAsItStartsLocked(*now, text, std::chrono::seconds(30));
        }
    }
    i.emitState();
    i.emitQueue();
}

void MusicPlayer::setDuck(bool on) {
    Impl& i = *impl_;
    std::lock_guard<std::mutex> g(i.m);
    i.ducked = on;
    i.player->setVolume(i.settings.volume * (on ? 0.3f : 1.f));
}

void MusicPlayer::setVocals(float level) {
    Impl& i = *impl_;
    std::lock_guard<std::mutex> g(i.m);
    const bool was = i.vocals < 0.999f;
    i.vocals = std::clamp(level, 0.f, 1.f);
    i.player->setVocals(i.vocals);
    if (was && i.vocals >= 0.999f) i.singStatus.clear();
    // Sing mode off while the PC vocals play: the song itself again, from the same spot (the stems would keep the
    // vocals level they were mixed at).
    if (i.vocals >= 0.999f) {
        const MusicQueue::Entry* cur = i.queue.current();
        if (cur && i.loaded && i.stemsPlaying.count(cur->id)) {
            const sonica::PlayerStatus st = i.player->status();
            i.startCurrentLocked(st.key == cur->id ? st.positionMs : 0, st.playing);
            i.setNextLocked();
        }
    }
    i.emitState();
}

void MusicPlayer::setSleep(int minutes, bool fade) {
    Impl& i = *impl_;
    std::lock_guard<std::mutex> g(i.m);
    i.sleepAt.reset();
    i.sleepAtEnd = false;
    i.player->setVolume(i.settings.volume);
    if (minutes < 0) {
        i.sleepAtEnd = true;
    } else if (minutes > 0) {
        i.sleepAt = Clock::now() + std::chrono::minutes(std::min(minutes, 24 * 60));
        i.sleepMinutes = minutes;
        i.sleepFade = fade;
    }
    i.setNextLocked();
    i.emitState();
    i.tickCv.notify_all();
}

MusicSettings MusicPlayer::settings() const {
    std::lock_guard<std::mutex> g(impl_->m);
    return impl_->settings;
}

Json MusicPlayer::state() const {
    std::lock_guard<std::mutex> g(impl_->m);
    return impl_->stateLocked();
}

Json MusicPlayer::queue() const {
    std::lock_guard<std::mutex> g(impl_->m);
    return impl_->queue.toJson();
}

#else  // builds without the players

struct MusicPlayer::Impl {};

MusicPlayer::MusicPlayer(MusicHost, const std::string&) {
    throw Error(ErrorCode::Unsupported, "This build has no music player");
}
MusicPlayer::~MusicPlayer() = default;
bool MusicPlayer::available() { return false; }
void MusicPlayer::restore(const Json&) {}
void MusicPlayer::play(std::vector<Json>, int, bool, int64_t) {}
void MusicPlayer::pause() {}
void MusicPlayer::resume() {}
void MusicPlayer::toggle() {}
void MusicPlayer::next() {}
void MusicPlayer::previous() {}
void MusicPlayer::seek(int64_t) {}
void MusicPlayer::stop() {}
bool MusicPlayer::jump(const std::string&) { return false; }
void MusicPlayer::add(std::vector<Json>, bool) {}
bool MusicPlayer::move(int, int) { return false; }
bool MusicPlayer::remove(const std::string&) { return false; }
void MusicPlayer::clearQueue() {}
void MusicPlayer::setShuffle(bool) {}
void MusicPlayer::setRepeat(MusicQueue::Repeat) {}
void MusicPlayer::setSettings(const MusicSettings&) {}
void MusicPlayer::setSleep(int, bool) {}
void MusicPlayer::setVocals(float) {}
void MusicPlayer::setDj(bool) {}
void MusicPlayer::djOpen(const std::string&) {}
void MusicPlayer::setDjSet(const std::string&) {}
void MusicPlayer::djSwitch(std::vector<Json>, const std::string&, Json) {}
void MusicPlayer::setDuck(bool) {}
std::vector<float> MusicPlayer::spectrum(int bands) const { return std::vector<float>(static_cast<size_t>(std::max(bands, 1)), 0.f); }
std::vector<float> MusicPlayer::levels(int bands) const { return std::vector<float>(static_cast<size_t>(std::max(bands, 1)), 0.f); }
MusicSettings MusicPlayer::settings() const { return {}; }
std::unique_ptr<sonica::Decoder> MusicPlayer::openSong(const Json&, std::string* error) {
    if (error) *error = "This build has no music player";
    return nullptr;
}
void MusicPlayer::setExternal(std::function<void(float*, int, int)>) {}
Json MusicPlayer::state() const { return Json::object(); }
Json MusicPlayer::queue() const { return Json::object(); }

#endif

} // namespace firefin
