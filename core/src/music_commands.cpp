// The music commands: the library copy (sync, lists, details, search), the queue and the player, and the audio
// settings. See docs/core-commands.md.
#include <algorithm>
#include <cctype>
#include <climits>
#include <chrono>
#include <unordered_map>
#include <random>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <ctime>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>

#include "firefin/core.hpp"
#include "firefin/error.hpp"
#include "firefin/log.hpp"
#include "firefin/url.hpp"
#include "autoeq.hpp"
#include "dj_clips.hpp"
#include "lyrics.hpp"
#include "mixes.hpp"
#include "listen_stats.hpp"
#include "genre_families.hpp"
#include "taste_picker.hpp"
#include "prompt_mix.hpp"
#include "sonic.hpp"
#include "room_tune.hpp"
#include "base64.hpp"
#include "radio.hpp"
#include "sonica/automix.hpp"
#include "sonica/dsp/eq_math.hpp"
#include "sound.hpp"
#include "palette.hpp"
#include "updates.hpp"
#include "params.hpp"
#include "dj.hpp"
#include "viz.hpp"

namespace firefin {
namespace {
std::string fnvHex(const std::string& s) {
    uint64_t h = 1469598103934665603ull;
    for (unsigned char c : s) h = (h ^ c) * 1099511628211ull;
    char buf[20];
    std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(h));
    return buf;
}

// Lowercase A–Z (searching by name).
std::string lowerAscii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// The first-run picker's picks, for the taste model and the mixes.
void applyPicks(mixes::Taste& taste, const Json& picks) {
    if (!picks.is_object()) return;
    for (const auto& g : picks.value("genres", Json::array()))
        if (g.is_string()) taste.pickedGenres.push_back(g.get<std::string>());
    for (const auto& a : picks.value("artists", Json::array()))
        if (a.is_string())
            if (std::string k = taste_picker::normName(a.get<std::string>()); !k.empty()) taste.pickedArtists.insert(k);
}

// "2024-05-01T12:30:00..." as seconds since 1970 (UTC), 0 when it isn't a date.
long long isoSeconds(const std::string& iso) {
    if (iso.size() < 10 || iso[4] != '-' || iso[7] != '-') return 0;
    const auto num = [&](size_t at, size_t n) {
        int v = 0;
        for (size_t i = at; i < at + n && i < iso.size(); i++) {
            if (iso[i] < '0' || iso[i] > '9') return -1;
            v = v * 10 + (iso[i] - '0');
        }
        return v;
    };
    int y = num(0, 4), m = num(5, 2), d = num(8, 2);
    if (y < 0 || m < 1 || m > 12 || d < 1) return 0;
    const int hh = iso.size() >= 19 ? std::max(0, num(11, 2)) : 0, mi = iso.size() >= 19 ? std::max(0, num(14, 2)) : 0,
              ss = iso.size() >= 19 ? std::max(0, num(17, 2)) : 0;
    // Days from 1970-01-01 (Howard Hinnant's days_from_civil).
    y -= m <= 2;
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = static_cast<unsigned>((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const long long days = era * 146097 + static_cast<long long>(doe) - 719468;
    return days * 86400 + hh * 3600 + mi * 60 + ss;
}

// The library's songs as the sound map's mixes see them, with how much the listener likes each.
std::vector<sonic::Song> sonicSongs(const mixes::Inputs& in, const mixes::Taste& taste) {
    std::unordered_map<std::string, long long> last;
    for (const auto& l : in.listens) {
        auto& v = last[l.songId];
        v = std::max(v, l.at);
    }
    std::vector<sonic::Song> out;
    out.reserve(in.songs.size());
    for (const auto& s : in.songs) {
        sonic::Song x;
        x.id = s.id;
        x.title = s.name;
        x.artist = s.artist;
        x.genres = s.genres;
        x.genres.insert(x.genres.end(), s.families.begin(), s.families.end());
        x.year = s.year;
        x.addedAt = isoSeconds(s.added);
        x.bpm = s.bpm > 0 ? static_cast<int>(std::lround(s.bpm)) : 0;
        x.energy = s.energy >= 0 ? static_cast<float>(s.energy) : -1.f;
        x.plays = s.plays;
        x.favorite = s.favorite;
        if (const auto it = last.find(s.id); it != last.end()) x.lastPlayedAt = it->second;
        x.taste = taste.avoided(s) ? -100.f : static_cast<float>(taste.score(s));
        out.push_back(std::move(x));
    }
    return out;
}

std::vector<Json> asList(const Json& arr) {
    std::vector<Json> out;
    if (arr.is_array())
        for (const auto& x : arr) out.push_back(x);
    return out;
}

// The DJ's moods, as the app shows them.
Json djMoods() {
    return Json::array({Json{{"id", "normal"}, {"name", "Normal"}}, Json{{"id", "hype"}, {"name", "Hype"}},
                        Json{{"id", "chill"}, {"name", "Chill"}}, Json{{"id", "sassy"}, {"name", "Sassy"}},
                        Json{{"id", "angry"}, {"name", "Angry"}}, Json{{"id", "sad"}, {"name", "Sad"}},
                        Json{{"id", "funny"}, {"name", "Funny"}}});
}
} // namespace


using namespace params;

namespace {

constexpr const char* kSettingsKey = "music.settings";

long long nowSecs() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
constexpr const char* kQueueKey = "music.queue";

} // namespace

MusicPlayer& Core::musicPlayer() {
    std::lock_guard<std::mutex> lock(musicMutex_);
    if (!musicPlayer_) {
        if (!MusicPlayer::available()) throw Error(ErrorCode::Unsupported, "This build has no music player");
        MusicHost host;
        host.playbackInfo = [this](const std::string& accountId, const std::string& itemId, int64_t startMs) {
            Open o = open(accountId);
            PlaybackRequest req;
            req.itemId = itemId;
            req.startMs = startMs;
            req.video = false;
            // A separate stream quality on mobile data (the app says which network it's on).
            const MusicSettings s = MusicSettings::fromJson(getSetting(kSettingsKey, Json::object()));
            const int kbps = metered_.load() ? s.mobileKbps : s.streamKbps;
            if (kbps > 0) req.maxBitrate = static_cast<int64_t>(kbps) * 1000;
            return o.connector->playbackInfo(o.session, req);
        };
        host.quickStream = [this](const std::string& accountId, const std::string& itemId) -> std::optional<PlaybackInfo> {
            const MusicSettings s = MusicSettings::fromJson(getSetting(kSettingsKey, Json::object()));
            if ((metered_.load() ? s.mobileKbps : s.streamKbps) > 0) return std::nullopt;  // the server converts it
            Open o = open(accountId);
            return o.connector->directAudio(o.session, itemId);
        };
        host.beat = [this](const std::string& accountId, const std::string& itemId) -> std::optional<MusicHost::Beat> {
            const Json a = musicLibrary_->analysis(accountId, itemId);
            if (!a.is_array() || a.size() < 4 || !a[2].is_number() || !a[3].is_number()) return std::nullopt;
            return MusicHost::Beat{a[2].get<float>(), a[3].get<float>(), a[1].is_number() ? a[1].get<float>() : -1.f};
        };
        host.report = [this](const std::string& accountId, const PlaybackReport& r) {
            Open o = open(accountId);
            o.connector->report(o.session, r);
        };
        host.played = [this](const std::string& accountId, const std::string& itemId) {
            musicLibrary_->played(accountId, itemId);
        };
        host.listened = [this](const std::string& accountId, const std::string& itemId, int64_t playedMs,
                               int64_t durationMs, bool finished) {
            musicLibrary_->recordListen(accountId, itemId, playedMs, durationMs, finished);
        };
        host.openStream = [this](const std::string& url, const Headers& headers) { return openStream(url, headers); };
        host.emit = [this](const std::string& type, const Json& data) { emit(type, data); };
        host.stems = [this](const std::string& accountId, const std::string& itemId, bool soon) -> Json {
            Open o = open(accountId);
            Json body{{"item", itemId}};
            if (soon) body["soon"] = true;
            HttpResponse r = o.connector->companion(o.session, "/jellywave/voice/karaoke/stems", {}, "POST", body.dump(), 20000);
            if (r.status == 502 || r.status == 503 || r.status == 504 || r.status == 0)
                return Json{{"state", "error"}, {"why", "your PC isn't answering"}, {"down", true}};
            if (!r.ok()) return Json{{"state", "error"}, {"why", "HTTP " + std::to_string(r.status)}};
            Json j;
            try {
                j = Json::parse(r.body);
            } catch (const std::exception&) {
                return Json{{"state", "error"}, {"why", "an answer that couldn't be read"}};
            }
            const std::string state = j.value("state", std::string());
            if (state == "done") {
                const std::string file = j.value("file", std::string());
                if (file.empty() || file.find("..") != std::string::npos) return Json{{"state", "error"}};
                Json headers = Json::array();
                for (const auto& [k, v] : o.connector->companionHeaders(o.session)) headers.push_back(Json::array({k, v}));
                return Json{{"state", "done"}, {"url", joinUrl(o.session.server.url, "/jellywave/voice/karaoke/" + file)},
                            {"headers", headers}};
            }
            if (state == "error") return Json{{"state", "error"}};
            return Json{{"state", "working"}, {"progress", j.value("progress", 0.0)}};
        };
        host.djVoice = [this](const std::string& accountId, const std::string& text) {
            const MusicSettings s = MusicSettings::fromJson(getSetting(kSettingsKey, Json::object()));
            if (s.djVoice.empty()) return std::string();
            return pcVoiceLine(accountId, s.djVoice, text, 75000, s.djMood, s.djFallback);
        };
        host.djWarm = [this](const std::string& accountId) {
            const MusicSettings s = MusicSettings::fromJson(getSetting(kSettingsKey, Json::object()));
            if (!s.djVoice.empty()) warmPcVoice(accountId);
        };
        host.radioMore = [this](const std::string& accountId, const std::string& mode, const std::vector<std::string>& original,
                                const std::vector<std::string>& inQueue, const std::string& current) -> std::vector<Json> {
            mixes::Inputs in;
            musicLibrary_->mixInputs(accountId, in);
            auto taste = mixes::Taste::build(in, mixes::Clock::now().nowSec);
            applyPicks(taste, getSetting("music.taste.picks." + accountId, Json::object()));
            const auto map = mode == "sonic" ? soundMap(accountId) : nullptr;
            const std::vector<sonic::Song> songs = map ? sonicSongs(in, taste) : std::vector<sonic::Song>{};
            std::unordered_map<std::string, std::string> albumOf;
            for (const auto& s : in.songs) albumOf[s.id] = s.albumId;
            std::mt19937 rnd(std::random_device{}());
            sonic::RadioInputs ri;
            ri.original = original;
            ri.current = current;
            ri.inQueue = std::set<std::string>(inQueue.begin(), inQueue.end());
            ri.avoid = taste.avoid;
            ri.avoid.insert(in.disliked.begin(), in.disliked.end());
            ri.songRadio = [&](const std::string& seed) { return mixes::radio(in.songs, taste, seed, rnd()); };
            ri.sonicRadio = [&](const std::vector<std::string>& seeds, const std::set<std::string>& avoid, int size) {
                return map ? sonic::radio(*map, songs, seeds, avoid, size, rnd()) : std::vector<std::string>{};
            };
            ri.albumOf = [&](const std::string& id) {
                const auto it = albumOf.find(id);
                return it == albumOf.end() ? std::string() : it->second;
            };
            ri.albumSongs = [&](const std::string& album) {
                std::vector<std::string> ids;
                try {
                    for (const auto& s : musicLibrary_->album(accountId, album).value("songs", Json::array()))
                        ids.push_back(s.value("id", std::string()));
                } catch (const std::exception&) {
                }
                return ids;
            };
            return asList(musicLibrary_->songsById(accountId, sonic::radioMore(mode, ri, rnd())));
        };
        host.djWrite = [this](const std::string& accountId, const std::string& draft, const Json& factsIn) {
            Json facts = factsIn;
            const Json name = getSetting("profile.name", Json(""));
            if (name.is_string() && !name.get<std::string>().empty()) facts["listener"] = name;
            Json body{{"draft", draft}, {"facts", facts}, {"max_chars", 180}, {"mood", facts.value("mood", std::string("normal"))}};
            if (const auto n = facts.find("next"); n != facts.end() && n->is_object()) {
                body["next_title"] = n->value("title", std::string());
                body["next_artist"] = n->value("artist", std::string());
            }
            Open o = open(accountId);
            HttpResponse r = o.connector->companion(o.session, "/jellywave/voice/dj/write", {}, "POST", body.dump(), 25000);
            if (!r.ok()) return draft;
            try {
                const std::string line = Json::parse(r.body).value("line", std::string());
                return line.empty() ? draft : line;
            } catch (const std::exception&) {
                return draft;
            }
        };
        host.saveQueue = [this](const Json& saved) {
            try {
                setSetting(kQueueKey, saved);
            } catch (const std::exception& e) {
                log::warn("music", std::string("Couldn't save the queue: ") + e.what());
            }
        };
        musicPlayer_ = std::make_unique<MusicPlayer>(std::move(host), config_.audioOutput);
        // Automix ("Mix it up") became the default: switched on once for settings saved before, then left alone.
        if (getSetting("music.automixDefault", Json(false)) != Json(true)) {
            Json saved = getSetting(kSettingsKey, Json::object());
            if (saved.is_object() && !saved.empty()) {
                saved["automix"] = true;
                saved["automixOrder"] = true;
                saved["automixStyle"] = "mix";
                setSetting(kSettingsKey, saved);
            }
            setSetting("music.automixDefault", true);
        }
        // Blending inside albums became the default too (Andy's choice): switched on once for settings saved before,
        // then left to the switch in the Automix options.
        if (getSetting("music.albumBlendDefault", Json(false)) != Json(true)) {
            Json saved = getSetting(kSettingsKey, Json::object());
            if (saved.is_object() && !saved.empty()) {
                saved["crossfadeSameAlbum"] = true;
                setSetting(kSettingsKey, saved);
            }
            setSetting("music.albumBlendDefault", true);
        }
        musicPlayer_->setSettings(MusicSettings::fromJson(getSetting(kSettingsKey, Json::object())));
        musicPlayer_->restore(getSetting(kQueueKey, Json()));
    }
    return *musicPlayer_;
}

void Core::pauseMusic() {
    releaseDeck();
    MusicPlayer* m = nullptr;
    {
        std::lock_guard<std::mutex> lock(musicMutex_);
        m = musicPlayer_.get();
    }
    if (m) m->pause();
}

// The songs a command names: an album, an artist, or ids (from the library copy, else from the server, in the
// order given).
std::vector<Json> Core::songsFor(const std::string& accountId, const Json& p) {
    const std::string albumId = optString(p, "albumId");
    const std::string artistId = optString(p, "artistId");
    const std::vector<std::string> ids = optStrings(p, "ids");
    if (albumId.empty() && artistId.empty() && ids.empty())
        throw Error(ErrorCode::InvalidArgument, "Say which songs: albumId, artistId or ids");
    std::vector<Json> songs = musicLibrary_->songsOf(accountId, albumId, artistId, ids);
    if (!ids.empty() && songs.size() < ids.size()) {
        // Some aren't in the copy (not synced yet, or from elsewhere): ask the server for them.
        Open o = open(accountId);
        ItemQuery q;
        q.ids = ids;
        q.types = {ItemType::Audio};
        q.limit = static_cast<int>(ids.size());
        std::map<std::string, Json> byId;
        for (auto& s : songs) byId[s.value("id", std::string())] = std::move(s);
        for (auto& m : o.connector->items(o.session, q).items) {
            m.accountId = accountId;
            if (!byId.count(m.id)) byId[m.id] = songJson(m);
        }
        songs.clear();
        for (const auto& id : ids)
            if (auto it = byId.find(id); it != byId.end()) songs.push_back(it->second);
    }
    if (!albumId.empty() && songs.empty()) {
        // An album the copy doesn't have yet.
        Open o = open(accountId);
        ItemQuery q;
        q.parentId = albumId;
        q.types = {ItemType::Audio};
        q.sortBy = SortBy::Index;
        q.limit = 0;
        for (auto& m : o.connector->items(o.session, q).items) {
            m.accountId = accountId;
            songs.push_back(songJson(m));
        }
    }
    return songs;
}

// The DJ's session, and the set kept ready for "Switch it up": made in the background with its line already made in
// the PC voice, so switching is instant (as Sonicwave's DJ keeps a spare set).
struct Core::DjState {
    std::mutex m;
    dj::Session session;
    std::string accountId;
    std::string playingId;  // the song playing when the spare was asked for (its artist is left out)
    uint64_t sessions = 0;
    uint64_t version = 0;  // goes up whenever the session moves on: a spare made before then is no good
    // A set made ahead: its songs, what the DJ says, and that line in the PC voice when there is one.
    struct Plan {
        dj::Set set;
        int step = 0;
        std::vector<Json> songs;
        std::string line, wav;
        std::string voice, mood;  // what wav was made in: a switch after the voice changed makes it again
    };
    std::optional<Plan> spare;
    uint64_t spareVersion = 0;
    std::thread worker;
    bool working = false;    // the worker is making a spare
    bool switching = false;  // a switch is being put together
    std::atomic<bool> stopping{false};
};

void Core::stopDj() {
    if (!dj_) return;
    {
        std::lock_guard<std::mutex> g(dj_->m);
        dj_->stopping = true;
    }
    if (dj_->worker.joinable()) dj_->worker.join();
}

namespace {

// Who a song is by, as the library copy keys it (mixes::artistKeyOf).
std::string artistNameOf(const Json& s) {
    std::string a = s.value("albumArtist", std::string());
    if (a.empty())
        for (const auto& x : s.value("artists", Json::array())) {
            a = x.value("name", std::string());
            break;
        }
    return a;
}

} // namespace

void Core::registerMusicCommands() {
    dj_ = std::make_shared<DjState>();
    // A DJ set in an order that mixes when Automix picks the songs (Pick songs that mix): the song it opens with
    // first, then nearest tempo next (the analyzer's tempos).
    const auto djOrder = [this](const std::string& accountId, const std::vector<std::string>& ids, size_t picked) {
        const MusicSettings ms = MusicSettings::fromJson(getSetting(kSettingsKey, Json::object()));
        if (!ms.automix || !ms.automixOrder) return ids;
        std::mt19937 rng(std::random_device{}());
        return dj::tempoOrder(ids, picked, [&](const std::string& id) -> std::optional<double> {
            const Json a = musicLibrary_->analysis(accountId, id);
            if (!a.is_array() || a.size() < 4 || !a[2].is_number()) return std::nullopt;
            return sonica::automix::bpmOfPeriod(a[2].get<float>());
        }, rng);
    };
    // A set for the DJ's session from the For You mixes, with its songs and what the DJ says before the first one.
    // playingId: the song playing (a switch stays away from its artist).
    const auto makeSet = [this, djOrder](const std::string& accountId, const dj::Session& session, bool switching,
                                const std::string& playingId) -> std::optional<DjState::Plan> {
        mixes::Inputs in;
        musicLibrary_->mixInputs(accountId, in);
        const auto clock = mixes::Clock::now();
        auto taste = mixes::Taste::build(in, clock.nowSec);
        applyPicks(taste, getSetting("music.taste.picks." + accountId, Json::object()));
        const auto all = mixes::forYou(in.songs, taste, in.listens, in.recent, clock);
        std::unordered_map<std::string, const mixes::Song*> byId;
        for (const auto& s : in.songs) byId[s.id] = &s;
        std::set<std::string> avoidArtists;
        if (auto it = byId.find(playingId); it != byId.end()) avoidArtists.insert(it->second->artistKey);
        // Songs the DJ plays (looked at only as their mix comes up).
        std::unordered_map<std::string, bool> okay;
        const auto ok = [&](const std::string& id) {
            if (auto it = okay.find(id); it != okay.end()) return it->second;
            bool good = !in.disliked.count(id);
            if (good) {
                const Json found = musicLibrary_->songsById(accountId, {id});
                good = found.is_array() && !found.empty() &&
                       dj::playable(found[0].value("name", std::string()), found[0].value("runtimeMs", int64_t{0}));
            }
            return okay[id] = good;
        };
        std::mt19937 rng(std::random_device{}());
        int step = session.step;
        auto set = dj::next(session, all, byId, taste, ok, switching, "", avoidArtists, rng, &step);
        if (!set) return std::nullopt;
        set->songIds = djOrder(accountId, set->songIds, set->picked);
        DjState::Plan plan;
        plan.songs = asList(musicLibrary_->songsById(accountId, set->songIds));
        if (plan.songs.empty()) return std::nullopt;
        plan.line = dj::switchLine(*set, plan.songs.front().value("name", std::string()), artistNameOf(plan.songs.front()), rng);
        plan.set = std::move(*set);
        plan.step = step;
        return plan;
    };
    // Gets the next switch ready in the background (once per change of the session).
    const auto prepareSpare = [this, makeSet](const std::string& playingId) {
        auto st = dj_;
        std::lock_guard<std::mutex> g(st->m);
        st->playingId = playingId;
        if (st->stopping || st->working || st->accountId.empty() || (st->spare && st->spareVersion == st->version)) return;
        if (st->worker.joinable()) st->worker.join();  // done already (working is false)
        st->working = true;
        st->worker = std::thread([this, st, makeSet] {
            // Made again when the session moved on meanwhile (a switch, the DJ restarted).
            while (true) {
                // Not straight away: the songs starting now come first (as Sonicwave waits before its spare set). 15 s;
                // the tests' short retry delay shortens it too.
                const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(std::max(10, config_.retryDelayMs * 10));
                while (!st->stopping && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(std::chrono::milliseconds(10));
                std::string accountId, playing;
                dj::Session session;
                uint64_t version = 0;
                {
                    std::lock_guard<std::mutex> lg(st->m);
                    if (st->stopping || st->accountId.empty()) {
                        st->working = false;
                        return;
                    }
                    accountId = st->accountId;
                    playing = st->playingId;
                    session = st->session;
                    version = st->version;
                }
                std::optional<DjState::Plan> plan;
                try {
                    plan = makeSet(accountId, session, true, playing);
                    // In the voice and mood chosen now (the switch checks they're still the ones chosen then).
                    const MusicSettings now = MusicSettings::fromJson(getSetting(kSettingsKey, Json::object()));
                    if (plan) {
                        plan->voice = now.djVoice;
                        plan->mood = now.djMood;
                    }
                    if (plan && !now.djVoice.empty() && !st->stopping)
                        plan->wav = pcVoiceLine(accountId, now.djVoice, plan->line, 75000, now.djMood, now.djFallback);
                } catch (const std::exception& e) {
                    log::warn("music", std::string("The DJ couldn't get the next switch ready: ") + e.what());
                }
                std::lock_guard<std::mutex> lg(st->m);
                if (version != st->version && !st->stopping) continue;
                st->working = false;
                if (plan && !st->stopping) {
                    st->spare = std::move(plan);
                    st->spareVersion = version;
                }
                return;
            }
        });
    };

    // ---- the library copy
    commands_["music.sync"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        const std::string only = optString(p, "libraryId");
        const bool full = optBool(p, "full", false);
        Open o = open(accountId);
        std::vector<Library> libs;
        for (auto& l : cachedLibraries(accountId))
            if ((only.empty() && l.collectionType == "music") || l.id == only) libs.push_back(l);
        if (!only.empty() && libs.empty()) throw Error(ErrorCode::NotFound, "No such library: " + only);
        for (const auto& l : libs) {
            const auto started = std::chrono::steady_clock::now();
            try {
                musicLibrary_->sync(*o.connector, o.session, accountId, l.id, [&](int done, int total) {
                    emit("music.sync", Json{{"accountId", accountId}, {"libraryId", l.id}, {"done", done}, {"total", total}});
                }, full);
                const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                    std::chrono::steady_clock::now() - started).count();
                log::info("music", l.name + " is up to date (" + std::to_string(ms) + " ms)");
            } catch (const Error& e) {
                log::warn("music", "Copying " + l.name + " failed: " + e.what());
                throw Error(e.code(), "Couldn't copy " + l.name + ": " + e.what(), e.httpStatus());
            }
        }
        // The playlists come along, and the music analyzer's measurements when the server has them; a problem
        // with either doesn't spoil the library copy.
        if (only.empty()) {
            try {
                musicLibrary_->syncPlaylists(*o.connector, o.session, accountId);
            } catch (const Error& e) {
                log::warn("music", std::string("Couldn't copy the playlists: ") + e.what());
            }
            syncAnalysis(o);
            // The taste from your other devices, and this one's for them.
            try {
                syncTaste(o, accountId);
            } catch (const std::exception& e) {
                log::debug("music", std::string("Couldn't share your taste with your other devices: ") + e.what());
            }
        }
        return musicLibrary_->status(accountId);
    };
    commands_["music.status"] = [this](const Json& p) { return musicLibrary_->status(requireString(p, "accountId")); };
    commands_["music.artists"] = [this](const Json& p) { return musicLibrary_->artists(requireString(p, "accountId"), p); };
    commands_["music.albums"] = [this](const Json& p) { return musicLibrary_->albums(requireString(p, "accountId"), p); };
    commands_["music.songs"] = [this](const Json& p) { return musicLibrary_->songs(requireString(p, "accountId"), p); };
    commands_["music.album"] = [this](const Json& p) {
        return musicLibrary_->album(requireString(p, "accountId"), requireString(p, "id"));
    };
    commands_["music.artist"] = [this](const Json& p) {
        return musicLibrary_->artist(requireString(p, "accountId"), requireString(p, "id"));
    };
    // ---- For You: the mixes, song radio, Instant mix and the taste page
    commands_["music.forYou"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        mixes::Inputs in;
        musicLibrary_->mixInputs(accountId, in);
        const auto clock = mixes::Clock::now();
        auto taste = mixes::Taste::build(in, clock.nowSec);
        applyPicks(taste, getSetting("music.taste.picks." + accountId, Json::object()));
        Json cards = Json::array();
        Json all = Json::object();
        for (const auto& m : mixes::forYou(in.songs, taste, in.listens, in.recent, clock)) {
            // Up to four covers for the card.
            std::vector<std::string> first(m.songIds.begin(), m.songIds.begin() + std::min<size_t>(4, m.songIds.size()));
            Json covers = Json::array();
            for (const auto& s : musicLibrary_->songsById(accountId, first))
                if (auto im = s.value("images", Json::object()).value("primary", std::string()); !im.empty()) covers.push_back(im);
            Json card{{"id", m.id}, {"kind", m.kind}, {"title", m.title}, {"subtitle", m.subtitle},
                      {"count", static_cast<int64_t>(m.songIds.size())}, {"covers", covers}};
            if (!m.c1.empty()) card["c1"] = m.c1, card["c2"] = m.c2;
            cards.push_back(std::move(card));
            all[m.id] = m.songIds;
        }
        // Kept so music.mix plays exactly what the card showed.
        setSetting("music.forYou." + accountId, all);
        return Json{{"mixes", cards}};
    };
    commands_["music.mix"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        const std::string id = requireString(p, "id");
        Json kept = getSetting("music.forYou." + accountId, Json::object());
        if (!kept.contains(id)) throw Error(ErrorCode::NotFound, "That mix isn't there any more");
        return Json{{"songs", musicLibrary_->songsById(accountId, kept[id].get<std::vector<std::string>>())}};
    };
    commands_["music.radio"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        mixes::Inputs in;
        musicLibrary_->mixInputs(accountId, in);
        const auto clock = mixes::Clock::now();
        auto taste = mixes::Taste::build(in, clock.nowSec);
        applyPicks(taste, getSetting("music.taste.picks." + accountId, Json::object()));
        const auto ids = mixes::radio(in.songs, taste, requireString(p, "id"), std::random_device{}());
        return Json{{"songs", musicLibrary_->songsById(accountId, ids)}};
    };
    commands_["music.instantMix"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        Open o = open(accountId);
        std::vector<std::string> ids;
        for (const auto& m : o.connector->instantMix(o.session, requireString(p, "id"), 100)) ids.push_back(m.id);
        // Songs the copy has (so they play like any other), else what the server sent.
        Json songs = musicLibrary_->songsById(accountId, ids);
        if (songs.empty()) throw Error(ErrorCode::NotFound, "The server has no instant mix for that");
        return Json{{"songs", songs}};
    };
    commands_["music.taste"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        mixes::Inputs in;
        musicLibrary_->mixInputs(accountId, in);
        auto taste = mixes::Taste::build(in, mixes::Clock::now().nowSec);
        applyPicks(taste, getSetting("music.taste.picks." + accountId, Json::object()));
        taste.learnNeighbours(in, soundMap(accountId).get());
        Json out = taste.summary(in, deviceNames(accountId));
        // Blocked artists as they were blocked (to unblock them), and the names of disliked songs no longer in the
        // library.
        Json artists = Json::array();
        std::unordered_map<std::string, std::string> blockedNames;
        for (const auto& b : musicLibrary_->blocked(accountId).value("blocked", Json::array())) {
            if (b.value("kind", "") == "artist")
                artists.push_back(Json{{"id", b.value("id", "")}, {"name", b.value("name", b.value("id", ""))}});
            else
                blockedNames[b.value("id", "")] = b.value("name", "");
        }
        out["blockedArtists"] = artists;
        for (auto& l : out["leftOut"])
            if (l["name"] == l["id"])
                if (auto it = blockedNames.find(l["id"].get<std::string>()); it != blockedNames.end() && !it->second.empty())
                    l["name"] = it->second;
        return out;
    };
    // The Stats page: listening time, plays, the top songs, artists, albums and genres, when you listen, streaks.
    commands_["music.stats"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        const std::string period = optString(p, "period", "month");
        if (period != "week" && period != "month" && period != "year" && period != "all")
            throw Error(ErrorCode::InvalidArgument, "The period is week, month, year or all");
        mixes::Inputs in;
        musicLibrary_->mixInputs(accountId, in);
        // Tests fix the time and the time zone.
        const long long now = p.contains("now") ? optInt(p, "now", 0) : mixes::Clock::now().nowSec;
        const int offset = p.contains("utcOffsetMin") ? static_cast<int>(optInt(p, "utcOffsetMin", 0)) : INT_MIN;
        Json out = stats::compute(in, period, now, offset, deviceNames(accountId));
        // The covers.
        for (auto& s : out["topSongs"]) {
            const Json song = musicLibrary_->song(accountId, s["id"].get<std::string>());
            if (song.is_object()) s["image"] = song.value("images", Json::object()).value("primary", std::string());
        }
        for (auto& a : out["topAlbums"]) a["image"] = musicLibrary_->albumImage(accountId, a["id"].get<std::string>());
        return out;
    };
    // The Genres page's artists: ones you like or might like, a different set every four hours.
    commands_["music.genreArtists"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        mixes::Inputs in;
        musicLibrary_->mixInputs(accountId, in);
        auto clock = mixes::Clock::now();
        // Tests move the clock: another four hours.
        if (p.contains("hoursFromNow")) {
            const long long h = optInt(p, "hoursFromNow", 0);
            clock.nowSec += h * 3600;
            const long long hours = clock.hour + h;
            clock.dayOfYear += static_cast<int>(hours >= 0 ? hours / 24 : (hours - 23) / 24);
            clock.hour = static_cast<int>(((hours % 24) + 24) % 24);
            clock.nextSlot += (h / 4) * 4 * 3600;
        }
        auto taste = mixes::Taste::build(in, clock.nowSec);
        applyPicks(taste, getSetting("music.taste.picks." + accountId, Json::object()));
        taste.learnNeighbours(in, soundMap(accountId).get());
        return mixes::genreArtists(in, taste, clock);
    };
    // The taste across devices: this device's listening log and blocks go to the server, the other devices' come back.
    commands_["music.taste.sync"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        Open o = open(accountId);
        return syncTaste(o, accountId);
    };
    // ---- the first-run picker: favourite genres, then artists (Sonica keeps the picks on the server as sonicaTaste)
    commands_["music.taste.picks"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        const std::string key = "music.taste.picks." + accountId;
        Json picks = getSetting(key, Json());
        // Not picked on this device: maybe already picked on another (or in the Sonica app).
        if (picks.is_null() && optBool(p, "check", false)) {
            try {
                Open o = open(accountId);
                if (auto saved = o.connector->serverPref(o.session, "sonicaTaste")) {
                    Json j = Json::parse(*saved);
                    if (j.is_object()) {
                        setSetting(key, j);
                        picks = j;
                        log::info("music", "Your genre and artist picks came from the server");
                    }
                }
            } catch (const std::exception& e) {
                log::debug("music", std::string("Couldn't check the server for picks: ") + e.what());
            }
        }
        Json genresOut = Json::array(), artistsOut = Json::array();
        std::string names;
        if (picks.is_object()) {
            for (const auto& g : picks.value("genres", Json::array()))
                if (g.is_string())
                    if (const auto* f = genres::family(g.get<std::string>())) {
                        genresOut.push_back(Json{{"id", f->id}, {"name", f->name}, {"c1", genres::colour(f->c1)}, {"c2", genres::colour(f->c2)}});
                        names += (names.empty() ? "" : ", ") + f->name;
                    }
            for (const auto& a : picks.value("artists", Json::array()))
                if (a.is_string()) artistsOut.push_back(a);
        }
        std::string describe;
        if (genresOut.empty() && artistsOut.empty()) describe = "Not picked yet. Tap to pick your favorite genres and artists.";
        else {
            const size_t n = artistsOut.size();
            describe = names + (names.empty() ? "" : " • ") + (n == 1 ? "1 artist" : std::to_string(n) + " artists");
        }
        return Json{{"asked", picks.is_object()}, {"genres", genresOut}, {"artists", artistsOut}, {"describe", describe}};
    };
    commands_["music.taste.picker"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        std::vector<taste_picker::Song> songs;
        musicLibrary_->pickerInputs(accountId, songs);
        const auto artists = taste_picker::artists(songs, musicLibrary_->fans(accountId), musicLibrary_->artistPriors());
        const auto images = musicLibrary_->artistImages(accountId);
        std::map<std::string, std::string> albumImages;
        const auto imageOf = [&](const taste_picker::Artist& a) {
            if (auto it = images.find(a.key); it != images.end()) return it->second;
            auto it = albumImages.find(a.albumId);
            if (it == albumImages.end()) it = albumImages.emplace(a.albumId, musicLibrary_->albumImage(accountId, a.albumId)).first;
            return it->second;
        };
        const auto artistJson = [&](const taste_picker::Artist* a) {
            const auto* f = genres::family(a->mainFamily());
            return Json{{"name", a->name}, {"key", a->key}, {"songs", a->songs}, {"image", imageOf(*a)},
                        {"genre", f ? f->name : ""}};
        };
        std::vector<std::string> picked;
        for (const auto& g : p.value("genres", Json::array()))
            if (g.is_string()) picked.push_back(g.get<std::string>());
        const std::string query = optString(p, "query");
        std::vector<const taste_picker::Artist*> list =
            !query.empty()    ? taste_picker::searchArtists(artists, query)
            : !picked.empty() ? taste_picker::artistChoices(artists, picked)
                              : taste_picker::topArtists(artists);
        Json artistsOut = Json::array();
        for (const auto* a : list) artistsOut.push_back(artistJson(a));
        Json genresOut = Json::array();
        if (optBool(p, "withGenres", true)) {
            for (const auto& c : taste_picker::genreChoices(artists)) {
                const auto* f = genres::family(c.family);
                Json who = Json::array(), pics = Json::array();
                for (size_t i = 0; i < c.artists.size() && i < 4; i++) {
                    who.push_back(c.artists[i]->name);
                    if (auto im = imageOf(*c.artists[i]); !im.empty()) pics.push_back(im);
                }
                genresOut.push_back(Json{{"id", f->id}, {"name", f->name}, {"c1", genres::colour(f->c1)},
                                         {"c2", genres::colour(f->c2)}, {"songs", c.songs},
                                         {"artistCount", static_cast<int64_t>(c.artists.size())}, {"artists", who},
                                         {"images", pics}});
            }
        }
        return Json{{"genres", genresOut}, {"artists", artistsOut}};
    };
    // What the well-known artists play, from MusicBrainz's voted genres (files' tags are often wrong: a pop singer
    // tagged "Electronic"). Up to `limit` artists, one request a second as MusicBrainz asks; the app calls again
    // until `left` is 0. Only artist names are sent.
    commands_["music.artistGenres.fetch"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        const size_t limit = static_cast<size_t>(std::clamp<long long>(optInt(p, "limit", 30), 1, 200));
        const auto todo = musicLibrary_->artistsNeedingGenres(accountId, limit + 1);
        int fetched = 0;
        for (size_t i = 0; i < todo.size() && i < limit; i++) {
            const auto& [key, name] = todo[i];
            std::string q = name;
            for (size_t at = 0; (at = q.find('"', at)) != std::string::npos; at += 2) q.replace(at, 1, "\\\"");
            HttpRequest req;
            req.url = "https://musicbrainz.org/ws/2/artist/?fmt=json&limit=5&query=" + urlEncode("artist:\"" + q + "\"");
            req.headers = {{"User-Agent", "Firefin/0.1 ( https://github.com/dxtchman/Firefin )"}, {"Accept", "application/json"}};
            req.timeoutMs = 15000;
            const auto started = std::chrono::steady_clock::now();
            HttpResponse r = http().send(req);
            if (r.status == 503) {  // asked too fast: try again on the next call
                std::this_thread::sleep_for(std::chrono::seconds(2));
                continue;
            }
            if (!r.ok()) break;  // offline or MusicBrainz down: next time
            Json tags = Json::array();
            try {
                const Json j = Json::parse(r.body);
                // The best match whose name (or an alias) is this artist.
                const Json* best = nullptr;
                const Json found = j.value("artists", Json::array());
                for (const auto& a : found) {
                    bool same = taste_picker::normName(a.value("name", "")) == key;
                    const Json aliases = a.value("aliases", Json::array());
                    for (const auto& al : aliases)
                        same = same || taste_picker::normName(al.value("name", "")) == key;
                    if (same && (!best || a.value("score", 0) > best->value("score", 0))) best = &a;
                }
                const Json found_tags = best ? best->value("tags", Json::array()) : Json::array();
                if (best)
                    for (const auto& t : found_tags)
                        if (t.value("count", 0) > 0) tags.push_back(Json::array({t.value("name", ""), t.value("count", 0)}));
            } catch (const std::exception&) {
            }
            musicLibrary_->storeArtistGenres(key, tags);
            fetched++;
            // MusicBrainz allows about one request a second.
            const auto spent = std::chrono::steady_clock::now() - started;
            if (spent < std::chrono::milliseconds(1100))
                std::this_thread::sleep_for(std::chrono::milliseconds(1100) - spent);
        }
        if (fetched > 0) musicLibrary_->classifyFamilies(accountId);
        const size_t left = musicLibrary_->artistsNeedingGenres(accountId, 100000).size();
        log::info("music", "Looked up " + std::to_string(fetched) + " artists' genres on MusicBrainz, " + std::to_string(left) + " to go");
        return Json{{"fetched", fetched}, {"left", static_cast<int64_t>(left)}};
    };
    commands_["music.taste.pick"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        const std::string key = "music.taste.picks." + accountId;
        Json picks;
        if (optBool(p, "skip", false)) {
            // Skipping the first time counts as done, with nothing picked; skipping a change keeps the old picks.
            if (!getSetting(key, Json()).is_null()) return Json::object();
            picks = Json{{"genres", Json::array()}, {"artists", Json::array()}, {"skipped", true}};
        } else {
            Json g = Json::array(), a = Json::array();
            for (const auto& x : p.value("genres", Json::array()))
                if (x.is_string() && genres::family(x.get<std::string>())) g.push_back(x);
            for (const auto& x : p.value("artists", Json::array()))
                if (x.is_string() && !x.get<std::string>().empty()) a.push_back(x);
            picks = Json{{"genres", g}, {"artists", a}, {"skipped", false}};
        }
        picks["at"] = static_cast<int64_t>(std::time(nullptr));
        setSetting(key, picks);
        // On the server too, so the picks follow you (best effort: the picks are saved here either way).
        try {
            Open o = open(accountId);
            o.connector->setServerPref(o.session, "sonicaTaste", picks.dump());
        } catch (const std::exception& e) {
            log::warn("music", std::string("Couldn't save your picks on the server: ") + e.what());
        }
        return Json::object();
    };
    commands_["music.block"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        musicLibrary_->block(accountId, requireString(p, "kind"), requireString(p, "id"), optString(p, "name"));
        return musicLibrary_->blocked(accountId);
    };
    commands_["music.unblock"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        musicLibrary_->unblock(accountId, requireString(p, "kind"), requireString(p, "id"));
        return musicLibrary_->blocked(accountId);
    };
    commands_["music.blocked"] = [this](const Json& p) { return musicLibrary_->blocked(requireString(p, "accountId")); };
    commands_["music.genres"] = [this](const Json& p) { return musicLibrary_->genres(requireString(p, "accountId"), p); };
    commands_["music.letters"] = [this](const Json& p) {
        return musicLibrary_->letters(requireString(p, "accountId"), requireString(p, "kind"), p);
    };
    // Folders are browsed on the server as they are, one level at a time.
    commands_["music.folders"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        Open o = open(accountId);
        std::string parent = optString(p, "parentId");
        if (parent.empty())
            for (const auto& l : cachedLibraries(accountId))
                if (l.collectionType == "music") {
                    parent = l.id;
                    break;
                }
        if (parent.empty()) throw Error(ErrorCode::NotFound, "There's no music library on this server");
        ItemQuery q;
        q.parentId = parent;
        q.recursive = false;
        q.sortBy = SortBy::Name;
        q.start = static_cast<int>(optInt(p, "start", 0));
        q.limit = static_cast<int>(std::clamp<long long>(optInt(p, "limit", 200), 1, 500));
        ItemPage page = o.connector->items(o.session, q);
        Json items = Json::array();
        for (auto& m : page.items) {
            m.accountId = accountId;
            items.push_back(toJson(m));
        }
        return Json{{"items", items}, {"total", page.total}, {"start", page.start}};
    };
    commands_["music.setFavorite"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        const std::string id = requireString(p, "id");
        Open o = open(accountId);
        UserData u = o.connector->setFavorite(o.session, id, requireBool(p, "favorite"));
        musicLibrary_->setFavorite(accountId, id, u.favorite);
        return Json{{"userData", toJson(u)}};
    };

    // ---- playlists: copied with the library, changed on the server and copied again
    commands_["music.playlists"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        Json out = musicLibrary_->playlists(accountId, p);
        // With the first page: the playlists the DJ made (music.prompt), newest first, for the top of the list.
        if (optInt(p, "start", 0) == 0) {
            const std::string search = lowerAscii(optString(p, "search"));
            Json dj = Json::array();
            for (const auto& h : getSetting("music.prompts." + accountId, Json::array())) {
                if (!h.is_object()) continue;
                const std::string title = h.value("title", std::string()), text = h.value("text", std::string());
                if (!search.empty() && lowerAscii(title).find(search) == std::string::npos &&
                    lowerAscii(text).find(search) == std::string::npos)
                    continue;
                std::vector<std::string> ids;
                for (const auto& x : h.value("ids", Json::array()))
                    if (x.is_string()) ids.push_back(x.get<std::string>());
                const auto shown = musicLibrary_->songsById(accountId, ids);
                Json covers = Json::array();
                int64_t runtime = 0;
                for (const auto& s : shown) {
                    runtime += s.value("runtimeMs", int64_t{0});
                    const std::string im = s.value("images", Json::object()).value("primary", std::string());
                    if (!im.empty() && covers.size() < 4 && std::find(covers.begin(), covers.end(), Json(im)) == covers.end())
                        covers.push_back(im);
                }
                dj.push_back(Json{{"id", h.value("id", std::string())}, {"name", title}, {"kind", "dj"}, {"text", text},
                                  {"summary", h.value("summary", std::string())}, {"childCount", static_cast<int64_t>(shown.size())},
                                  {"runtimeMs", runtime}, {"covers", covers}, {"at", h.value("at", 0LL)}});
            }
            out["djTotal"] = static_cast<int64_t>(dj.size());
            out["dj"] = std::move(dj);
        }
        return out;
    };
    commands_["music.playlist"] = [this](const Json& p) {
        return musicLibrary_->playlist(requireString(p, "accountId"), requireString(p, "id"));
    };
    commands_["music.playlist.create"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        const std::string name = requireString(p, "name");
        Open o = open(accountId);
        const std::string id = o.connector->createPlaylist(o.session, name, optStrings(p, "ids"));
        musicLibrary_->syncPlaylist(*o.connector, o.session, accountId, id);
        return musicLibrary_->playlist(accountId, id);
    };
    commands_["music.playlist.add"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        const std::string id = requireString(p, "id");
        Open o = open(accountId);
        o.connector->addToPlaylist(o.session, id, optStrings(p, "ids"));
        musicLibrary_->syncPlaylist(*o.connector, o.session, accountId, id);
        return musicLibrary_->playlist(accountId, id);
    };
    commands_["music.playlist.remove"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        const std::string id = requireString(p, "id");
        Open o = open(accountId);
        o.connector->removeFromPlaylist(o.session, id, optStrings(p, "entryIds"));
        musicLibrary_->syncPlaylist(*o.connector, o.session, accountId, id);
        return musicLibrary_->playlist(accountId, id);
    };
    commands_["music.playlist.delete"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        const std::string id = requireString(p, "id");
        Open o = open(accountId);
        o.connector->deletePlaylist(o.session, id);
        musicLibrary_->forgetPlaylist(accountId, id);
        return Json::object();
    };
    // ---- now playing: lyrics, the waveform, the cover's colours
    commands_["music.lyrics"] = [this](const Json& p) { return songLyrics(requireString(p, "accountId"), requireString(p, "id")); };
    commands_["music.waveform"] = [this](const Json& p) {
        return songWaveform(requireString(p, "accountId"), requireString(p, "id"));
    };
    commands_["music.palette"] = [](const Json& p) {
        std::vector<uint32_t> pixels;
        if (auto it = p.find("pixels"); it != p.end() && it->is_array())
            for (const Json& v : *it)
                if (v.is_number_integer()) pixels.push_back(static_cast<uint32_t>(v.get<int64_t>()));
        return Json{{"colors", palette::pick(pixels)}, {"song", palette::song(pixels)}};
    };
    commands_["music.search"] = [this](const Json& p) {
        return musicLibrary_->search(requireString(p, "accountId"), requireString(p, "query"),
                                     static_cast<int>(optInt(p, "limit", 20)));
    };

    // ---- playing
    commands_["music.play"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        std::vector<Json> songs = songsFor(accountId, p);
        if (songs.empty()) throw Error(ErrorCode::NotFound, "There's nothing to play there");
        int start = static_cast<int>(optInt(p, "start", 0));
        if (const std::string id = optString(p, "startId"); !id.empty())
            for (size_t i = 0; i < songs.size(); i++)
                if (songs[i].value("id", std::string()) == id) start = static_cast<int>(i);
        const bool shuffle = optBool(p, "shuffle", false);
        // Shuffle play with no song picked starts anywhere.
        if (shuffle && !p.contains("start") && !p.contains("startId"))
            start = static_cast<int>(std::random_device{}() % songs.size());
        pauseVideo();  // one thing plays at a time
        releaseDeck();
        musicPlayer().play(std::move(songs), start, shuffle, optInt(p, "startMs", 0));
        return musicPlayer().state();
    };
    commands_["music.state"] = [this](const Json&) { return musicPlayer().state(); };
    commands_["music.pause"] = [this](const Json&) {
        musicPlayer().pause();
        return musicPlayer().state();
    };
    commands_["music.resume"] = [this](const Json&) {
        pauseVideo();
        releaseDeck();
        musicPlayer().resume();
        return musicPlayer().state();
    };
    commands_["music.toggle"] = [this](const Json&) {
        releaseDeck();
        musicPlayer().toggle();
        return musicPlayer().state();
    };
    commands_["music.next"] = [this](const Json&) {
        musicPlayer().next();
        return musicPlayer().state();
    };
    commands_["music.previous"] = [this](const Json&) {
        musicPlayer().previous();
        return musicPlayer().state();
    };
    commands_["music.seek"] = [this](const Json& p) {
        musicPlayer().seek(static_cast<int64_t>(optInt(p, "positionMs", 0)));
        return musicPlayer().state();
    };
    commands_["music.stop"] = [this](const Json&) {
        musicPlayer().stop();
        return musicPlayer().state();
    };
    commands_["music.jump"] = [this](const Json& p) {
        if (!musicPlayer().jump(requireString(p, "entryId")))
            throw Error(ErrorCode::NotFound, "That song isn't in the queue");
        return musicPlayer().state();
    };

    // ---- the queue
    commands_["music.queue"] = [this](const Json&) { return musicPlayer().queue(); };
    commands_["music.queue.add"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        std::vector<Json> songs = songsFor(accountId, p);
        if (songs.empty()) throw Error(ErrorCode::NotFound, "There's nothing to add there");
        musicPlayer().add(std::move(songs), optBool(p, "next", false));
        return musicPlayer().queue();
    };
    commands_["music.queue.move"] = [this](const Json& p) {
        if (!musicPlayer().move(static_cast<int>(optInt(p, "from", -1)), static_cast<int>(optInt(p, "to", -1))))
            throw Error(ErrorCode::InvalidArgument, "Those positions aren't in the queue");
        return musicPlayer().queue();
    };
    commands_["music.queue.remove"] = [this](const Json& p) {
        if (!musicPlayer().remove(requireString(p, "entryId")))
            throw Error(ErrorCode::NotFound, "That song isn't in the queue");
        return musicPlayer().queue();
    };
    commands_["music.queue.clear"] = [this](const Json&) {
        musicPlayer().clearQueue();
        return musicPlayer().queue();
    };
    commands_["music.setShuffle"] = [this](const Json& p) {
        musicPlayer().setShuffle(requireBool(p, "on"));
        return musicPlayer().state();
    };
    commands_["music.setRepeat"] = [this](const Json& p) {
        const std::string mode = requireString(p, "mode");
        auto r = repeatFromId(mode);
        if (!r) throw Error(ErrorCode::InvalidArgument, "Repeat is off, all or one, not " + mode);
        musicPlayer().setRepeat(*r);
        return musicPlayer().state();
    };

    // ---- the audio settings (Profile)
    commands_["music.settings.get"] = [this](const Json&) {
        return MusicSettings::fromJson(getSetting(kSettingsKey, Json::object())).toJson();
    };
    // ---- sound: EQ presets, the curve, headphone correction (AutoEQ), sing mode
    commands_["music.eq.presets"] = [this](const Json&) {
        Json out = Json::array();
        for (const auto& p : sonica::EqMath::builtIn()) out.push_back(Json{{"name", p.name}, {"group", p.group}, {"own", false}});
        for (const auto& p : getSetting("music.eq.ownPresets", Json::array()))
            if (p.is_object()) out.push_back(Json{{"name", p.value("name", std::string())}, {"group", "Yours"}, {"own", true}});
        return Json{{"presets", out}};
    };
    // A preset's gains for 10, 15 or 31 bands (built-in ones are written for 10 and stretched).
    commands_["music.eq.preset"] = [this](const Json& p) {
        const std::string name = requireString(p, "name");
        const int n = static_cast<int>(optInt(p, "bands", 10));
        const auto& counts = sonica::EqMath::bandCounts();
        if (std::find(counts.begin(), counts.end(), n) == counts.end())
            throw Error(ErrorCode::InvalidArgument, "An EQ has 10, 15 or 31 bands");
        std::vector<float> values;
        for (const auto& own : getSetting("music.eq.ownPresets", Json::array()))
            if (own.is_object() && own.value("name", std::string()) == name)
                for (const auto& v : own.value("bands", Json::array())) values.push_back(v.is_number() ? v.get<float>() : 0.f);
        if (!values.empty()) {
            const auto from = sonica::EqMath::defaultFreqsFor(static_cast<int>(values.size()));
            values = sonica::EqMath::resample(values, from, sonica::EqMath::defaultFreqsFor(n));
        } else if (const auto* preset = sonica::EqMath::findPreset(name)) {
            values = sonica::EqMath::presetFor(preset->values, n);
        } else {
            throw Error(ErrorCode::NotFound, "No preset called " + name);
        }
        return Json{{"name", name}, {"bands", values}};
    };
    // A layout's frequencies and labels ("31", "1k", "16k"), and gains carried over to it from another layout.
    commands_["music.eq.layout"] = [](const Json& p) {
        const int n = static_cast<int>(optInt(p, "bands", 10));
        const auto& counts = sonica::EqMath::bandCounts();
        if (std::find(counts.begin(), counts.end(), n) == counts.end())
            throw Error(ErrorCode::InvalidArgument, "An EQ has 10, 15 or 31 bands");
        const auto freqs = sonica::EqMath::defaultFreqsFor(n);
        Json labels = Json::array();
        for (float f : freqs) labels.push_back(sonica::EqMath::freqLabel(f));
        Json out{{"freqs", freqs}, {"labels", labels}};
        std::vector<float> from;
        for (const auto& v : p.value("from", Json::array())) from.push_back(v.is_number() ? v.get<float>() : 0.f);
        if (std::find(counts.begin(), counts.end(), static_cast<int>(from.size())) != counts.end())
            out["bands"] = sonica::EqMath::resample(from, sonica::EqMath::defaultFreqsFor(static_cast<int>(from.size())), freqs);
        else
            out["bands"] = std::vector<float>(static_cast<size_t>(n), 0.f);
        return out;
    };
    commands_["music.eq.savePreset"] = [this](const Json& p) {
        const std::string name = requireString(p, "name");
        Json bands = Json::array();
        for (const auto& v : p.value("bands", Json::array())) bands.push_back(std::clamp(v.is_number() ? v.get<float>() : 0.f, -12.f, 12.f));
        const auto& counts = sonica::EqMath::bandCounts();
        if (std::find(counts.begin(), counts.end(), static_cast<int>(bands.size())) == counts.end())
            throw Error(ErrorCode::InvalidArgument, "An EQ has 10, 15 or 31 bands");
        Json own = Json::array();
        for (const auto& o : getSetting("music.eq.ownPresets", Json::array()))
            if (o.is_object() && o.value("name", std::string()) != name) own.push_back(o);
        own.push_back(Json{{"name", name}, {"bands", bands}});
        setSetting("music.eq.ownPresets", own);
        return Json{{"name", name}, {"bands", bands}};
    };
    commands_["music.eq.deletePreset"] = [this](const Json& p) {
        const std::string name = requireString(p, "name");
        Json own = Json::array();
        for (const auto& o : getSetting("music.eq.ownPresets", Json::array()))
            if (o.is_object() && o.value("name", std::string()) != name) own.push_back(o);
        setSetting("music.eq.ownPresets", own);
        return Json::object();
    };
    // The whole curve (headphone correction, the bands, bass and treble) for drawing, and how far Prevent clipping
    // turns things down. Of the settings saved, or of "sound" when given (to draw a change before it's saved).
    commands_["music.eq.curve"] = [this](const Json& p) {
        Json sound = p.contains("sound") ? p["sound"] : MusicSettings::fromJson(getSetting(kSettingsKey, Json::object())).sound;
        const sonica::SoundSettings s = soundFrom(sound);
        std::vector<float> hz;
        for (int i = 0; i < 96; i++) hz.push_back(static_cast<float>(20.0 * std::pow(1000.0, i / 95.0)));
        return Json{{"hz", hz}, {"db", sonica::EqMath::responseDb(s, hz)}, {"guardDb", sonica::EqMath::guardDb(s)}};
    };
    // Headphones AutoEQ has measured (its index is kept for two weeks), for a search.
    commands_["music.autoeq.search"] = [this](const Json& p) {
        Json kept = getSetting("autoeq.index", Json::object());
        const long long age = nowSecs() - kept.value("fetchedAt", 0LL);
        std::string text = kept.value("text", std::string());
        if (text.empty() || age > 14 * 24 * 3600) {
            HttpRequest req;
            req.url = std::string(autoeq::kRaw) + "INDEX.md";
            req.headers = {{"User-Agent", "Firefin"}};
            req.timeoutMs = 30000;
            HttpResponse r = http().send(req);
            if (r.ok() && !r.body.empty()) {
                text = r.body;
                setSetting("autoeq.index", Json{{"fetchedAt", nowSecs()}, {"text", text}});
            } else if (text.empty()) {
                throw Error(r.answered() ? ErrorCode::Http : ErrorCode::Network, "Couldn't get AutoEQ's list of headphones");
            }
        }
        Json out = Json::array();
        for (const auto& e : autoeq::matches(autoeq::parseIndex(text), optString(p, "query")))
            out.push_back(Json{{"name", e.name}, {"source", e.source}, {"path", e.path}});
        return Json{{"headphones", out}};
    };
    // One headphone's correction, to put in the sound settings as "correction".
    commands_["music.autoeq.get"] = [this](const Json& p) {
        autoeq::Entry e{requireString(p, "name"), optString(p, "source"), requireString(p, "path")};
        if (e.path.find("..") != std::string::npos) throw Error(ErrorCode::InvalidArgument, "That isn't an AutoEQ headphone");
        HttpRequest req;
        req.url = std::string(autoeq::kRaw) + autoeq::parametricPath(e);
        req.headers = {{"User-Agent", "Firefin"}};
        HttpResponse r = http().send(req);
        if (!r.ok()) throw Error(r.answered() ? ErrorCode::NotFound : ErrorCode::Network, "Couldn't get that headphone's correction");
        auto profile = autoeq::parseParametric(e.name, e.source, r.body);
        if (!profile) throw Error(ErrorCode::Parse, "That headphone's correction has no filters");
        Json j = autoeq::toJson(*profile);
        j["on"] = true;
        return j;
    };
    // ---- the DJ's voices from the PC (the companion on the server, /jellywave/voice/)
    // {"cached": true}: the list from last time at once, without asking the PC (the picker shows it straight away,
    // then asks again). Each answer from the PC is kept, with the lines each voice says in the picker.
    // chosenMissing: the voice chosen (djVoice) isn't one the PC has now (a voice it used to have): the pickers say
    // so and keep showing it as the choice until another is picked.
    const auto voicesReply = [this](const Json& voices) {
        const MusicSettings s = MusicSettings::fromJson(getSetting(kSettingsKey, Json::object()));
        bool listed = false;
        for (const auto& v : voices)
            if (v.is_object() && v.value("id", std::string()) == s.djVoice) listed = true;
        return Json{{"voices", voices}, {"chosen", s.djVoice}, {"chosenMissing", !s.djVoice.empty() && !voices.empty() && !listed},
                    {"mood", s.djMood}, {"moods", djMoods()}, {"fallback", s.djFallback}};
    };
    commands_["music.dj.voices"] = [this, voicesReply](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        const std::string listKey = "music.djVoice.list." + accountId;
        if (optBool(p, "cached", false)) {
            const Json kept = getSetting(listKey, Json::object());
            Json reply = voicesReply(kept.is_object() ? kept.value("voices", Json::array()) : Json::array());
            reply["cached"] = true;
            return reply;
        }
        Open o = open(accountId);
        HttpResponse r = o.connector->companion(o.session, "/jellywave/voice/voices", {}, "GET", "", 20000);
        if (!r.ok()) {
            const std::string why = r.status == 404 ? "your server doesn't have the PC voice set up"
                                    : (r.status == 502 || r.status == 503 || r.status == 504) ? "your PC isn't answering (is it on?)"
                                    : r.status == 401 ? "not signed in"
                                    : r.status == 0 ? "the server didn't answer"
                                                    : "HTTP " + std::to_string(r.status);
            throw Error(r.status == 404 ? ErrorCode::NotFound : ErrorCode::Network, "Can't reach your PC's voice: " + why);
        }
        Json out = Json::array();
        Json versions = Json::object();
        Json samples = Json::object();
        try {
            const Json j = Json::parse(r.body);
            for (const auto& v : j.value("voices", Json::array())) {
                if (!v.is_object()) continue;
                out.push_back(Json{{"id", v.value("id", "")}, {"name", v.value("name", "")}});
                versions[v.value("id", "")] = v.value("v", 0LL);
            }
            // Sidecar's own picker lines (it makes every voice's ahead); the old companion has none.
            if (const auto it = j.find("samples"); it != j.end() && it->is_object())
                for (const auto& [mood, text] : it->items())
                    if (text.is_string() && text.get<std::string>().find("{N}") != std::string::npos) samples[mood] = text;
        } catch (const std::exception&) {
            throw Error(ErrorCode::Parse, "Your PC's voice sent a list that couldn't be read");
        }
        // Each voice's version: lines saved from before a voice was remade aren't used.
        setSetting("music.djVoice.versions", versions);
        setSetting("music.djVoice.samples." + accountId, samples);
        setSetting(listKey, Json{{"voices", out}});
        return voicesReply(out);
    };
    // ---- the sound map from the PC (vectors.bin): Sonic radio, Sonic Adventure, playlists from a sentence
    commands_["music.sound.sync"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        const std::string etagKey = "music.sound.etag." + accountId;
        Headers extra;
        const Json etag = getSetting(etagKey, Json(""));
        if (etag.is_string() && !etag.get<std::string>().empty() && soundMap(accountId)) extra.emplace_back("If-None-Match", etag.get<std::string>());
        Open o = open(accountId);
        HttpResponse r = o.connector->companion(o.session, "/jellywave/voice/sound/vectors", extra, "GET", "", 90000);
        if (r.status == 304) {
            const auto m = soundMap(accountId);
            return Json{{"songs", m ? m->size() : 0}, {"changed", false}};
        }
        if (!r.ok())
            throw Error(r.status == 404 ? ErrorCode::NotFound : ErrorCode::Network,
                        r.status == 404 ? "Your PC hasn't made a sound map yet" : "Can't reach your PC's sound map (HTTP " + std::to_string(r.status) + ")");
        auto parsed = sonic::SoundMap::parse(r.body);
        if (!parsed) throw Error(ErrorCode::Parse, "Your PC's sound map couldn't be read");
        auto map = std::make_shared<const sonic::SoundMap>(std::move(*parsed));
        if (!config_.dataDir.empty() && config_.dataDir != ":memory:") {
            namespace fs = std::filesystem;
            std::error_code ec;
            const fs::path dir = fs::path(config_.dataDir) / "sound";
            fs::create_directories(dir, ec);
            std::ofstream out(dir / (fnvHex(accountId) + ".bin"), std::ios::binary);
            out.write(r.body.data(), static_cast<std::streamsize>(r.body.size()));
        }
        setSetting(etagKey, r.header("ETag"));
        const size_t n = map->size();
        {
            std::lock_guard<std::mutex> g(soundMutex_);
            soundMaps_[accountId] = std::move(map);
        }
        return Json{{"songs", n}, {"changed", true}};
    };
    // The Automix settings as the apps show them (they set them with music.settings.set, then ask again).
    commands_["music.automix"] = [this](const Json&) {
        return automixSettings(MusicSettings::fromJson(getSetting(kSettingsKey, Json::object())));
    };
    commands_["music.radioModes"] = [this](const Json&) {
        Json modes = Json::array();
        for (const auto& m : sonic::radioModes()) modes.push_back(Json{{"id", m.id}, {"title", m.title}, {"subtitle", m.subtitle}});
        return Json{{"modes", modes}, {"mode", MusicSettings::fromJson(getSetting(kSettingsKey, Json::object())).radioMode}};
    };
    commands_["music.sonicRadio"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        const std::string id = requireString(p, "id");
        mixes::Inputs in;
        musicLibrary_->mixInputs(accountId, in);
        auto taste = mixes::Taste::build(in, mixes::Clock::now().nowSec);
        applyPicks(taste, getSetting("music.taste.picks." + accountId, Json::object()));
        std::vector<std::string> ids;
        bool sonicOk = false;
        if (const auto map = soundMap(accountId)) {
            std::set<std::string> avoid = taste.avoid;
            avoid.insert(in.disliked.begin(), in.disliked.end());
            ids = sonic::radio(*map, sonicSongs(in, taste), {id}, avoid, 50, std::random_device{}());
            if (!ids.empty()) {
                ids.insert(ids.begin(), id);
                sonicOk = true;
            }
        }
        // Not on the map (or no map yet): song radio.
        if (!sonicOk) ids = mixes::radio(in.songs, taste, id, std::random_device{}());
        return Json{{"songs", musicLibrary_->songsById(accountId, ids)}, {"sonic", sonicOk}};
    };
    commands_["music.adventure"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        const auto map = soundMap(accountId);
        if (!map) throw Error(ErrorCode::NotFound, "Sonic Adventure needs your PC's sound map");
        mixes::Inputs in;
        musicLibrary_->mixInputs(accountId, in);
        auto taste = mixes::Taste::build(in, mixes::Clock::now().nowSec);
        const int steps = static_cast<int>(p.value("steps", 0));
        const auto ids = sonic::adventure(*map, sonicSongs(in, taste), requireString(p, "from"), requireString(p, "to"), steps,
                                          std::set<std::string>(in.disliked.begin(), in.disliked.end()));
        if (ids.empty()) throw Error(ErrorCode::NotFound, "One of those songs isn't on your PC's sound map yet");
        return Json{{"songs", musicLibrary_->songsById(accountId, ids)}};
    };
    commands_["music.prompt"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        const std::string text = requireString(p, "text");
        mixes::Inputs in;
        musicLibrary_->mixInputs(accountId, in);
        auto taste = mixes::Taste::build(in, mixes::Clock::now().nowSec);
        applyPicks(taste, getSetting("music.taste.picks." + accountId, Json::object()));
        std::vector<sonic::Song> songs = sonicSongs(in, taste);
        std::set<std::string> genreSet, artistSet;
        for (const auto& s : songs) {
            genreSet.insert(s.genres.begin(), s.genres.end());
            artistSet.insert(s.mainArtist());
            size_t at = 0;
            while (at <= s.artist.size()) {
                const size_t comma = s.artist.find(", ", at);
                const std::string part = s.artist.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
                if (!part.empty()) artistSet.insert(part);
                if (comma == std::string::npos) break;
                at = comma + 2;
            }
        }
        prompt_mix::Query q = prompt_mix::parse(text, {genreSet.begin(), genreSet.end()}, {artistSet.begin(), artistSet.end()});
        // How the sentence sounds, from the PC (its sentence model), when there's a sound map to match it on.
        const auto map = soundMap(accountId);
        prompt_mix::Heard heard;
        if (map) {
            const prompt_mix::Captions caps = prompt_mix::captions(text, q);
            Json texts = Json::array();
            for (const auto& t : caps.main) texts.push_back(t);
            for (const auto& t : caps.excludes) texts.push_back(t);
            try {
                Open o = open(accountId);
                HttpResponse r = o.connector->companion(o.session, "/jellywave/voice/sound/text", {}, "POST",
                                                        Json{{"texts", texts}}.dump(), 30000);
                if (r.ok()) {
                    std::vector<std::vector<float>> vectors;
                    for (const auto& v : Json::parse(r.body).value("vectors", Json::array())) vectors.push_back(v.get<std::vector<float>>());
                    heard = prompt_mix::heard(caps, vectors);
                }
            } catch (const std::exception& e) {
                log::info("music", std::string("The PC couldn't hear the sentence: ") + e.what());
            }
        }
        const auto result = prompt_mix::make(q, songs, mixes::Clock::now().nowSec, std::random_device{}(), map.get(),
                                             heard.text ? &*heard.text : nullptr, heard.excludes);
        q.closest = !result.exact;
        q.heard = result.heard;
        std::vector<std::string> ids;
        for (const auto& id : result.ids)
            if (!in.disliked.count(id)) ids.push_back(id);
        const std::string title = prompt_mix::title(text);
        const std::string summary = q.summary();
        // Kept, newest first, 30 of them: the playlists the DJ made.
        const std::string key = "music.prompts." + accountId;
        Json history = getSetting(key, Json::array());
        if (!history.is_array()) history = Json::array();
        const std::string id = "p" + std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(
                                                        std::chrono::system_clock::now().time_since_epoch()).count());
        Json entry{{"id", id}, {"text", text}, {"title", title}, {"summary", summary}, {"ids", ids},
                   {"at", mixes::Clock::now().nowSec}};
        Json kept = Json::array({entry});
        for (const auto& h : history)
            if (kept.size() < 30 && h.value("text", std::string()) != text) kept.push_back(h);
        setSetting(key, kept);
        return Json{{"id", id}, {"title", title}, {"summary", summary}, {"exact", result.exact}, {"heard", result.heard},
                    {"songs", musicLibrary_->songsById(accountId, ids)}};
    };
    commands_["music.prompts"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        Json out = Json::array();
        for (const auto& h : getSetting("music.prompts." + accountId, Json::array()))
            if (h.is_object())
                out.push_back(Json{{"id", h.value("id", "")}, {"text", h.value("text", "")}, {"title", h.value("title", "")},
                                   {"summary", h.value("summary", "")}, {"count", h.value("ids", Json::array()).size()},
                                   {"at", h.value("at", 0LL)}});
        return Json{{"prompts", out}};
    };
    commands_["music.prompt.songs"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        const std::string id = requireString(p, "id");
        for (const auto& h : getSetting("music.prompts." + accountId, Json::array()))
            if (h.is_object() && h.value("id", "") == id) {
                std::vector<std::string> ids;
                for (const auto& x : h.value("ids", Json::array())) ids.push_back(x.get<std::string>());
                return Json{{"title", h.value("title", "")}, {"summary", h.value("summary", "")}, {"songs", musicLibrary_->songsById(accountId, ids)}};
            }
        throw Error(ErrorCode::NotFound, "That playlist is gone");
    };
    commands_["music.prompt.delete"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        const std::string id = requireString(p, "id");
        const std::string key = "music.prompts." + accountId;
        Json kept = Json::array();
        for (const auto& h : getSetting(key, Json::array()))
            if (h.is_object() && h.value("id", "") != id) kept.push_back(h);
        setSetting(key, kept);
        return Json{{"ok", true}};
    };
    commands_["music.dj.moods"] = [this](const Json&) {
        return Json{{"moods", djMoods()}, {"mood", MusicSettings::fromJson(getSetting(kSettingsKey, Json::object())).djMood}};
    };
    commands_["music.dj.sample"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        const std::string voice = optString(p, "voice", "");
        const std::string name = optString(p, "name", "your DJ");
        const std::string mood = optString(p, "mood", "normal");
        static const std::map<std::string, std::string> kHello = {
            {"normal", "Hey, I'm {N}. I'll be your DJ. Let's get into it."},
            {"hype", "Hey hey! I'm {N}, your DJ, and we are about to have the best time. Let's go!"},
            {"chill", "Hey, I'm {N}. I'll be your DJ tonight. Kick back, I've got the music."},
            {"sassy", "Hi, I'm {N}. I'll be your DJ, and honestly? Your playlist needed me."},
            {"angry", "I'm {N}. I'm your DJ. Yes, I'm doing this. No, I'm not happy about it."},
            {"sad", "Hi. I'm {N}. I'll be your DJ. I picked some songs. I hope they help."},
            {"funny", "Hi, I'm {N}, your DJ. I have no idea what I'm doing, but the music is great."},
        };
        const auto it = kHello.find(mood);
        std::string text = it == kHello.end() ? kHello.at("normal") : it->second;
        // A PC voice says the PC's own line for the mood when it sent one: those are made ahead and come at once.
        if (!voice.empty()) {
            const Json pcLines = getSetting("music.djVoice.samples." + accountId, Json::object());
            if (pcLines.is_object() && pcLines.contains(mood) && pcLines[mood].is_string()) text = pcLines[mood].get<std::string>();
        }
        if (const auto at = text.find("{N}"); at != std::string::npos) text.replace(at, 3, name);
        // The phone's own voice: just the words, for the phone to say.
        if (voice.empty()) return Json{{"text", text}, {"mood", mood}};
        // Exactly as the DJ will say its lines: the same voice and mood, and Sidecar's backup voice only when the
        // DJ would use it too (djFallback).
        const MusicSettings s = MusicSettings::fromJson(getSetting(kSettingsKey, Json::object()));
        std::string why;
        const std::string wav = pcVoiceLine(accountId, voice, text, 150000, mood, s.djFallback, &why);
        if (wav.empty() && why == "missing") throw Error(ErrorCode::NotFound, "That voice isn't on your PC any more: pick another");
        if (wav.empty() && why == "standIn")
            throw Error(ErrorCode::Network, "Your PC's natural voice isn't ready (its graphics card is busy): try again in a minute");
        if (wav.empty()) throw Error(ErrorCode::Network, "Couldn't make the sample on your PC");
        return Json{{"wav", wav}, {"text", text}, {"mood", mood}};
    };
    // The DJ voice picker opened (or the DJ is starting): the PC loads its voice now, in the background, so what
    // isn't made ahead doesn't wait for it. Quick; {"ok": false} when the PC didn't answer.
    commands_["music.dj.warm"] = [this](const Json& p) {
        return Json{{"ok", warmPcVoice(requireString(p, "accountId"))}};
    };
    // A DJ line or a sample (a WAV file from music.dj.say or music.dj.sample) played by the core, for desktop apps
    // that have no player of their own for it (Linux). duck: the music is turned down while it talks.
    commands_["music.dj.play"] = [this](const Json& p) {
        const std::string wav = requireString(p, "wav");
        if (!std::filesystem::exists(wav)) throw Error(ErrorCode::NotFound, "That line isn't on this computer");
        std::shared_ptr<DjClips> clips;
        {
            std::lock_guard<std::mutex> g(djClipsMutex_);
            if (!djClips_) djClips_ = std::make_shared<DjClips>([this](bool on) { musicPlayer().setDuck(on); });
            clips = djClips_;
        }
        clips->play(wav, optBool(p, "duck", false));
        return Json::object();
    };
    commands_["music.dj.quiet"] = [this](const Json&) {
        std::shared_ptr<DjClips> clips;
        {
            std::lock_guard<std::mutex> g(djClipsMutex_);
            clips = djClips_;
        }
        if (clips) clips->stop();
        return Json::object();
    };
    // ---- Room Tune: the phone plays the sweep and records it; the core works out the speaker's correction
    commands_["music.roomTune.sweep"] = [this](const Json&) {
        const auto sw = room_tune::sweep();
        std::string pcm(sw.size() * 2, '\0');
        for (size_t i = 0; i < sw.size(); i++) {
            const auto v = static_cast<int16_t>(static_cast<int>(sw[i] * 32767));
            pcm[2 * i] = static_cast<char>(v & 0xFF);
            pcm[2 * i + 1] = static_cast<char>((v >> 8) & 0xFF);
        }
        return Json{{"sampleRate", room_tune::kRate}, {"pre", room_tune::kPre}, {"post", room_tune::kPost},
                    {"pcm", base64::encode(pcm)}};
    };
    commands_["music.roomTune.analyze"] = [this](const Json& p) {
        const std::string raw = base64::decode(requireString(p, "recording"));
        std::vector<double> heard(raw.size() / 2);
        for (size_t i = 0; i < heard.size(); i++) {
            const auto v = static_cast<int16_t>(static_cast<uint8_t>(raw[2 * i]) | (static_cast<uint8_t>(raw[2 * i + 1]) << 8));
            heard[i] = v / 32768.0;
        }
        const auto sw = room_tune::sweep();
        std::vector<double> played(heard.size(), 0.0);
        for (size_t i = 0; i < sw.size() && room_tune::kPre + i < played.size(); i++) played[room_tune::kPre + i] = sw[i];
        try {
            const auto r = room_tune::analyze(heard, played, optString(p, "route", "this speaker"));
            Json profile = autoeq::toJson(r.profile);
            profile["on"] = true;
            return Json{{"hz", room_tune::grid()}, {"measured", r.measured}, {"corrected", r.corrected},
                        {"summary", r.summary}, {"profile", profile}};
        } catch (const room_tune::TooQuiet& e) {
            throw Error(ErrorCode::InvalidArgument, e.what());
        }
    };
    // ---- the DJ: a set from today's daylist, every change blended, a line said as each song starts
    commands_["music.dj"] = [this, prepareSpare, djOrder](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        if (!optBool(p, "on", true)) {
            musicPlayer().setDj(false);
            std::lock_guard<std::mutex> g(dj_->m);
            dj_->session = dj::Session{};
            dj_->accountId.clear();
            dj_->spare.reset();
            dj_->version++;
            return musicPlayer().state();
        }
        mixes::Inputs in;
        musicLibrary_->mixInputs(accountId, in);
        const auto clock = mixes::Clock::now();
        auto taste = mixes::Taste::build(in, clock.nowSec);
        applyPicks(taste, getSetting("music.taste.picks." + accountId, Json::object()));
        const auto all = mixes::forYou(in.songs, taste, in.listens, in.recent, clock);
        if (all.empty()) throw Error(ErrorCode::NotFound, "There's nothing for the DJ to play yet");
        // The daylist when there is one, else the first mix.
        const mixes::Mix* set = &all.front();
        for (const auto& m : all)
            if (m.kind == "daylist") set = &m;
        const std::vector<std::string> ids = djOrder(accountId, set->songIds, set->songIds.size());
        std::vector<Json> songs;
        for (const auto& s : musicLibrary_->songsById(accountId, ids)) songs.push_back(s);
        if (songs.empty()) throw Error(ErrorCode::NotFound, "There's nothing for the DJ to play yet");
        pauseVideo();
        releaseDeck();
        musicPlayer().setDj(true);
        musicPlayer().play(std::move(songs), 0, false);
        musicPlayer().setDjSet(set->title);
        {
            // A new session that starts with this set: its first few songs and their artists, as a set of its own.
            std::unordered_map<std::string, const mixes::Song*> byId;
            for (const auto& s : in.songs) byId[s.id] = &s;
            dj::Set first{set->kind, set->title, set->subtitle, ids, std::min<size_t>(6, ids.size()), {}};
            for (size_t i = 0; i < first.picked; i++)
                if (auto it = byId.find(first.songIds[i]); it != byId.end() &&
                    std::find(first.artists.begin(), first.artists.end(), it->second->artistKey) == first.artists.end())
                    first.artists.push_back(it->second->artistKey);
            std::lock_guard<std::mutex> g(dj_->m);
            dj_->session = dj::Session{};
            dj_->session.id = ++dj_->sessions;
            dj_->accountId = accountId;
            dj::commit(dj_->session, first, false, 0);
            dj_->spare.reset();
            dj_->version++;
        }
        prepareSpare(ids.front());
        const int h = clock.hour;
        const std::string hello = h < 5 ? "Up late? Let's keep it going." : h < 12 ? "Good morning." : h < 17 ? "Good afternoon." : "Good evening.";
        // "daylist • mellow indie Friday evening" → "mellow indie Friday evening".
        const std::string mark = "• ";
        const size_t at = set->title.find(mark);
        const std::string what = at == std::string::npos ? set->title : set->title.substr(at + mark.size());
        // In the PC voice when one is chosen (said once it's made), so the DJ has the one voice from the start.
        musicPlayer().djOpen(hello + " Here's a set for your " + what + ".");
        return musicPlayer().state();
    };
    // "Switch it up": a different kind of set right away (the spare one when it's ready), the DJ saying so.
    commands_["music.dj.switch"] = [this, makeSet, prepareSpare](const Json&) {
        const Json now = musicPlayer().state();
        if (!now.value("dj", false)) throw Error(ErrorCode::InvalidArgument, "The DJ isn't on");
        const Json playing = now.value("song", Json(nullptr));
        const std::string playingId = playing.is_object() ? playing.value("id", std::string()) : std::string();
        auto st = dj_;
        std::string accountId;
        dj::Session session;
        std::optional<DjState::Plan> plan;
        uint64_t version = 0;
        {
            std::lock_guard<std::mutex> g(st->m);
            if (st->accountId.empty()) throw Error(ErrorCode::InvalidArgument, "The DJ isn't on");
            if (st->switching) return now;  // one at a time
            st->switching = true;
            accountId = st->accountId;
            session = st->session;
            version = st->version;
            if (st->spare && st->spareVersion == st->version) plan = std::move(st->spare);
            st->spare.reset();
        }
        struct Done {
            std::shared_ptr<DjState> st;
            ~Done() {
                std::lock_guard<std::mutex> g(st->m);
                st->switching = false;
            }
        } done{st};
        const bool ahead = plan.has_value();
        if (!plan) plan = makeSet(accountId, session, true, playingId);
        if (!plan) throw Error(ErrorCode::NotFound, "The DJ couldn't find a different set to switch to");
        log::info("music", "The DJ switches it up: " + plan->set.title + (ahead ? " (made ahead)" : ""));
        {
            std::lock_guard<std::mutex> g(st->m);
            if (st->version != version) return musicPlayer().state();  // turned off or restarted meanwhile
            dj::commit(st->session, plan->set, true, plan->step);
            st->version++;
        }
        const MusicSettings ms = MusicSettings::fromJson(getSetting(kSettingsKey, Json::object()));
        Json say{{"text", plan->line}, {"mood", ms.djMood}};
        if (!plan->wav.empty() && plan->voice == ms.djVoice && plan->mood == ms.djMood) say["wav"] = plan->wav;
        const std::string first = plan->songs.front().value("id", std::string());
        musicPlayer().djSwitch(std::move(plan->songs), plan->set.title, say);
        prepareSpare(first);
        return musicPlayer().state();
    };
    commands_["music.duck"] = [this](const Json& p) {
        musicPlayer().setDuck(optBool(p, "on", true));
        return Json::object();
    };
    // ---- internet radio (radio-browser.info): search, popular, favourites, playing a station
    commands_["radio.search"] = [this](const Json& p) {
        return Json{{"stations", radio::search(http(), optString(p, "query"),
                                               static_cast<int>(std::clamp<long long>(optInt(p, "limit", 50), 1, 200)))}};
    };
    commands_["radio.favorites"] = [this](const Json&) { return Json{{"stations", getSetting("radio.favorites", Json::array())}}; };
    commands_["radio.favorite"] = [this](const Json& p) {
        if (!p.contains("station") || !p["station"].is_object()) throw Error(ErrorCode::InvalidArgument, "Which station?");
        const Json station = p["station"];
        const std::string id = station.value("id", std::string());
        Json list = Json::array();
        for (const auto& s : getSetting("radio.favorites", Json::array()))
            if (s.value("id", std::string()) != id) list.push_back(s);
        if (optBool(p, "on", true)) list.insert(list.begin(), station);
        setSetting("radio.favorites", list);
        return Json{{"stations", list}};
    };
    // Songs saved on the phone (the app reads them from the system's media index): played from their files.
    commands_["music.local.play"] = [this](const Json& p) {
        if (!p.contains("songs") || !p["songs"].is_array() || p["songs"].empty()) throw Error(ErrorCode::InvalidArgument, "Which songs?");
        std::vector<Json> songs;
        for (const auto& s : p["songs"]) {
            const std::string path = s.value("path", std::string());
            if (path.empty() || path[0] != '/') continue;
            // file:// with the characters a path can't carry as they are written as %XX.
            std::string url = "file://";
            for (unsigned char ch : path) {
                if (std::isalnum(ch) || std::strchr("/-_.~!$&'()*+,;=:@", ch)) url += static_cast<char>(ch);
                else {
                    char buf[4];
                    std::snprintf(buf, sizeof buf, "%%%02X", ch);
                    url += buf;
                }
            }
            const std::string artist = s.value("artist", std::string());
            Json song{{"id", "local:" + s.value("id", path)}, {"name", s.value("title", std::string())}, {"album", s.value("album", std::string())},
                      {"albumArtist", artist}, {"artists", artist.empty() ? Json::array() : Json::array({Json{{"name", artist}}})},
                      {"runtimeMs", s.value("durationMs", 0LL)}, {"streamUrl", url}, {"local", true}};
            songs.push_back(std::move(song));
        }
        if (songs.empty()) throw Error(ErrorCode::InvalidArgument, "Those songs have no files");
        pauseVideo();
        releaseDeck();
        musicPlayer().play(std::move(songs), static_cast<int>(optInt(p, "start", 0)), optBool(p, "shuffle", false));
        return musicPlayer().state();
    };
    commands_["radio.play"] = [this](const Json& p) {
        if (!p.contains("station") || !p["station"].is_object()) throw Error(ErrorCode::InvalidArgument, "Which station?");
        Json station = p["station"];
        if (station.value("streamUrl", std::string()).empty()) throw Error(ErrorCode::InvalidArgument, "That station has no address");
        station["radio"] = true;
        pauseVideo();
        releaseDeck();
        musicPlayer().play({station}, 0, false);
        return musicPlayer().state();
    };
    // The visualizer: called many times a second while now playing shows.
    commands_["music.spectrum"] = [this](const Json& p) {
        return Json{{"bands", musicPlayer().spectrum(static_cast<int>(std::clamp<long long>(optInt(p, "bands", 48), 1, 128)))}};
    };
    // Now playing's moving parts (the waveform, the ring round the cover, the play button's ring): the music read as
    // Sonicwave reads it, about 30 times a second while it shows.
    struct VizState {
        std::mutex m;
        viz::Live live;
        std::chrono::steady_clock::time_point last{};
    };
    commands_["music.viz"] = [this, vs = std::make_shared<VizState>()](const Json&) {
        const Json state = musicPlayer().state();
        const bool moving = state.value("playing", false);
        const std::vector<float> spectrum = moving ? musicPlayer().levels(36) : std::vector<float>{};
        std::lock_guard<std::mutex> g(vs->m);
        const auto now = std::chrono::steady_clock::now();
        const double dt = vs->last == std::chrono::steady_clock::time_point{}
                              ? 33.0
                              : std::chrono::duration<double, std::milli>(now - vs->last).count();
        vs->last = now;
        vs->live.update(spectrum, moving, dt);
        return Json{{"levels", vs->live.levels()}, {"bass", vs->live.bass()}, {"energy", vs->live.energy()},
                    {"playing", moving}, {"still", vs->live.still()}, {"positionMs", state.value("positionMs", int64_t{0})},
                    {"blend", state.value("blend", Json(nullptr))}};
    };
    // Sing mode: the vocals turned down (to vocals, default 0, which is remembered) or back.
    commands_["music.sing"] = [this](const Json& p) {
        float vocals = getSetting("music.singVocals", 0.0).get<float>();
        if (p.contains("vocals")) {
            vocals = std::clamp(static_cast<float>(p["vocals"].get<double>()), 0.f, 1.f);
            setSetting("music.singVocals", vocals);
        }
        musicPlayer().setVocals(optBool(p, "on", true) ? vocals : 1.f);
        Json state = musicPlayer().state();
        state["singVocals"] = vocals;
        return state;
    };
    // The sleep timer: minutes (0 = off), or endOfSong; fade out over the last 30 seconds (default on).
    commands_["music.sleep"] = [this](const Json& p) {
        const int minutes = optBool(p, "endOfSong", false) ? -1 : static_cast<int>(std::clamp<long long>(optInt(p, "minutes", 0), 0, 24 * 60));
        musicPlayer().setSleep(minutes, optBool(p, "fade", true));
        return musicPlayer().state();
    };
    // Which network the phone is on: metered (mobile data) streams at mobileKbps from the next song.
    commands_["music.network"] = [this](const Json& p) {
        metered_.store(optBool(p, "metered", false));
        // An update waiting for Wi-Fi may come down now.
        if (updates_) updates_->wake();
        return Json{{"metered", metered_.load()}};
    };
    commands_["music.settings.set"] = [this](const Json& p) {
        // Only what's given changes.
        Json merged = MusicSettings::fromJson(getSetting(kSettingsKey, Json::object())).toJson();
        if (p.is_object())
            for (auto it = p.begin(); it != p.end(); ++it) merged[it.key()] = it.value();
        const MusicSettings s = MusicSettings::fromJson(merged);
        setSetting(kSettingsKey, s.toJson());
        {
            std::lock_guard<std::mutex> lock(musicMutex_);
            if (musicPlayer_) musicPlayer_->setSettings(s);
        }
        return s.toJson();
    };
}

} // namespace firefin

namespace firefin {

namespace {

constexpr long long kLyricsRetrySeconds = 7 * 24 * 3600;  // words-only and "none" are asked about again weekly

Json lyricsReply(const std::string& text, const std::string& source) {
    const auto lines = lyrics::parse(text);
    const bool timed = !lines.empty() && lines.front().timeMs >= 0;
    return Json{{"lines", lyrics::toJson(lines)}, {"timed", timed}, {"source", lines.empty() ? "" : source}};
}

} // namespace

// The server's lyrics first; then LRCLIB, as the Sonica app does (timed beats words-only). What's found is kept,
// and words-only or nothing is looked for again after a week.
Json Core::songLyrics(const std::string& accountId, const std::string& songId) {
    Json saved = musicLibrary_->savedLyrics(accountId, songId);
    const bool fresh = saved.is_object() && nowSecs() - saved["fetchedAt"].get<long long>() < kLyricsRetrySeconds;
    if (saved.is_object() && (saved["timed"].get<bool>() || fresh))
        return lyricsReply(saved["text"].get<std::string>(), saved["source"].get<std::string>());

    std::string plain, plainSource;
    try {
        Open o = open(accountId);
        const std::string fromServer = o.connector->lyrics(o.session, songId);
        if (lyrics::isTimed(fromServer)) {
            musicLibrary_->saveLyrics(accountId, songId, fromServer, true, "server");
            return lyricsReply(fromServer, "server");
        }
        if (!fromServer.empty()) plain = fromServer, plainSource = "server";
    } catch (const Error& e) {
        log::debug("music", std::string("No lyrics from the server: ") + e.what());
    }
    if (plain.empty() && saved.is_object()) plain = saved["text"].get<std::string>(), plainSource = saved["source"].get<std::string>();

    const Json song = musicLibrary_->song(accountId, songId);
    if (song.is_object() && getSetting("music.settings", Json::object()).value("onlineLyrics", true)) {
        std::string artist;
        for (const auto& a : song.value("artists", Json::array())) {
            if (!artist.empty()) artist += ", ";
            artist += a.value("name", std::string());
        }
        try {
            const std::string found = lyrics::fromLrclib(http(), song.value("name", std::string()), artist,
                                                         song.value("albumArtist", std::string()),
                                                         song.value("album", std::string()), song.value("runtimeMs", int64_t{0}));
            if (lyrics::isTimed(found) || (plain.empty() && !found.empty())) {
                musicLibrary_->saveLyrics(accountId, songId, found, lyrics::isTimed(found), "lrclib");
                return lyricsReply(found, "lrclib");
            }
            if (found.empty() && plain.empty()) musicLibrary_->saveLyrics(accountId, songId, "", false, "");
        } catch (const Error& e) {
            // Network trouble: nothing is remembered, so it's tried again next time.
            log::debug("music", std::string("LRCLIB: ") + e.what());
        }
    }
    if (!plain.empty()) musicLibrary_->saveLyrics(accountId, songId, plain, false, plainSource);
    return lyricsReply(plain, plainSource);
}

// The song's waveform: kept from earlier, or its 140 bytes from the analyzer's waves file on the server.
Json Core::songWaveform(const std::string& accountId, const std::string& songId) {
    std::vector<double> bars = musicLibrary_->savedWave(accountId, songId);
    if (bars.empty()) {
        const int record = musicLibrary_->waveRecord(accountId, songId);
        const Json kept = getSetting("music.analysis." + accountId, Json::object());
        const std::string file = kept.value("waves", std::string());
        const int count = kept.value("bars", 0);
        if (record >= 0 && !file.empty() && count > 0) {
            Open o = open(accountId);
            const long long start = static_cast<long long>(record) * count;
            HttpResponse r = o.connector->companion(
                o.session, "/jellywave/" + file,
                {{"Range", "bytes=" + std::to_string(start) + "-" + std::to_string(start + count - 1)}});
            // Only the exact piece will do (a server that ignores Range sends the whole file).
            if (r.status != 206 || static_cast<int>(r.body.size()) != count)
                log::info("music", "No waveform for " + songId + ": the server answered " + std::to_string(r.status) +
                                       " with " + std::to_string(r.body.size()) + " bytes" +
                                       (r.error.empty() ? "" : " (" + r.error + ")"));
            if (r.status == 206 && static_cast<int>(r.body.size()) == count) {
                musicLibrary_->saveWave(accountId, songId, r.body);
                bars = musicLibrary_->savedWave(accountId, songId);
            }
        }
    }
    if (bars.empty() && musicLibrary_->waveRecord(accountId, songId) < 0)
        log::debug("music", "No waveform for " + songId + ": the music analyzer hasn't measured it");
    if (bars.empty()) return Json{{"bars", nullptr}, {"shaped", nullptr}};
    return Json{{"bars", bars}, {"shaped", viz::shape(bars)}};
}

// The taste across devices, as the old PC companion's taste.py did it but with nothing to install: each device keeps
// its own listening log, blocks and unblocks in the user's display preferences on the server ("taste.<device id>"),
// and reads every other device's. So a dislike on the phone is a dislike on the desktop, the desktop's listening
// shapes the phone's mixes and stats, and a reinstalled app gets its history back.
Json Core::syncTaste(Open& o, const std::string& accountId) {
    const std::string mine = "taste." + identity_.deviceId;
    const auto prefs = o.connector->serverPrefs(o.session);
    if (!prefs) throw Error(ErrorCode::Unsupported, "This server has no place to keep your taste");
    const std::string namesKey = "music.taste.devices." + accountId;
    Json names = getSetting(namesKey, Json::object());
    if (!names.is_object()) names = Json::object();
    int received = 0, devices = 0;
    for (const auto& [key, value] : *prefs) {
        if (key.rfind("taste.", 0) != 0 || key == mine) continue;
        const std::string device = key.substr(6);
        try {
            const Json payload = Json::parse(value);
            received += musicLibrary_->tasteImport(accountId, device, payload);
            names[device] = Json{{"name", payload.value("device", std::string("Another device"))}};
            devices++;
        } catch (const std::exception& e) {
            log::debug("music", "Skipped another device's taste: " + std::string(e.what()));
        }
    }
    setSetting(namesKey, names);
    // Ours, unless it's what the server already has.
    const std::string payload = musicLibrary_->tasteExport(accountId, identity_.deviceName).dump();
    bool sent = false;
    if (const auto it = prefs->find(mine); it == prefs->end() || it->second != payload) {
        o.connector->setServerPref(o.session, mine, payload);
        sent = true;
    }
    if (received > 0) log::info("music", std::to_string(received) + " listens came from your other devices");
    return Json{{"sent", sent}, {"received", received}, {"devices", devices}};
}

std::unordered_map<std::string, std::string> Core::deviceNames(const std::string& accountId) {
    std::unordered_map<std::string, std::string> out;
    const Json names = getSetting("music.taste.devices." + accountId, Json::object());
    if (names.is_object())
        for (const auto& [id, v] : names.items())
            if (v.is_object()) out[id] = v.value("name", std::string("Another device"));
    return out;
}

// The music analyzer's analysis.json (tempo, energy, beats and where each waveform is), when the server offers it
// to signed-in users. Asked for with the last ETag, so an unchanged file costs one small answer.
void Core::syncAnalysis(Open& o) {
    const std::string key = "music.analysis." + o.account.id;
    Json kept = getSetting(key, Json::object());
    Headers extra;
    // Version 2 also keeps the artists' fan counts: a copy from before is fetched again once.
    if (const std::string etag = kept.value("etag", std::string()); !etag.empty() && kept.value("v", 0) >= 2)
        extra.emplace_back("If-None-Match", etag);
    HttpResponse r;
    try {
        r = o.connector->companion(o.session, "/jellywave/analysis.json", extra);
    } catch (const Error&) {
        return;
    }
    if (r.status == 304 || !r.ok()) return;
    try {
        const Json analysis = Json::parse(r.body);
        if (analysis.value("version", 0) != 1) return;
        const int songs = musicLibrary_->storeAnalysis(o.account.id, analysis);
        std::string waves = analysis.value("waves", std::string());
        // Only a file name that's safe to put in an address.
        bool safe = waves.rfind("waves-", 0) == 0 && waves.size() < 64;
        for (char c : waves)
            if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '.') safe = false;
        setSetting(key, Json{{"etag", r.header("ETag")}, {"waves", safe ? waves : ""}, {"bars", analysis.value("bars", 0)},
                             {"songs", songs}, {"v", 2}});
        log::info("music", "The music analyzer's results: " + std::to_string(songs) + " songs");
    } catch (const std::exception& e) {
        log::warn("music", std::string("Couldn't read the music analyzer's results: ") + e.what());
    }
}

// Asks the PC to load its voice now (Sidecar's /warm returns at once and loads in the background).
bool Core::warmPcVoice(const std::string& accountId) {
    try {
        Open o = open(accountId);
        return o.connector->companion(o.session, "/jellywave/voice/warm", {}, "POST", "{}", 8000).ok();
    } catch (const std::exception&) {
        return false;
    }
}

// One line in a PC voice, made by Sidecar on the PC behind the server (Chatterbox on its graphics card) and kept on
// the phone (the DJ's openers and the picker's samples come back often; up to 40 MB). "" when it can't be made. The
// same line asked for twice at once (a sample being fetched ahead and tapped) is fetched once. A line Sidecar's
// backup voice said (X-Voice-Fallback: its graphics card was busy) is another voice: "" unless standIn (then played
// but not kept). why: "missing" (no such voice on the PC), "standIn" (the backup voice said it), "failed".
std::string Core::pcVoiceLine(const std::string& accountId, const std::string& voice, const std::string& text, int timeoutMs,
                              const std::string& mood, bool standIn, std::string* why) {
    if (config_.dataDir.empty() || config_.dataDir == ":memory:" || text.empty()) return {};
    namespace fs = std::filesystem;
    const fs::path dir = fs::path(config_.dataDir) / "djvoice";
    const long long version = getSetting("music.djVoice.versions", Json::object()).value(voice, 0LL);
    const std::string moodKey = mood.empty() || mood == "normal" ? "" : "~" + mood;
    const std::string key = fnvHex(voice + moodKey + "@" + std::to_string(version) + "|" + text);
    const fs::path file = dir / (key + ".wav");
    std::error_code ec;
    if (fs::exists(file, ec)) return file.string();
    static std::mutex fetchingMutex;
    static std::map<std::string, std::weak_ptr<std::mutex>> fetching;
    std::shared_ptr<std::mutex> one;
    {
        std::lock_guard<std::mutex> g(fetchingMutex);
        one = fetching[key].lock();
        if (!one) fetching[key] = one = std::make_shared<std::mutex>();
    }
    std::lock_guard<std::mutex> only(*one);
    if (fs::exists(file, ec)) return file.string();
    Open o = open(accountId);
    HttpResponse r = o.connector->companion(o.session, "/jellywave/voice/speak", {}, "POST",
                                            Json{{"text", text}, {"voice", voice}, {"mood", mood.empty() ? "normal" : mood}}.dump(), timeoutMs);
    if (!r.ok() || r.body.size() < 44 || r.body.compare(0, 4, "RIFF") != 0) {
        log::warn("music", "The PC voice didn't make a line (HTTP " + std::to_string(r.status) + ")");
        if (why) *why = r.status == 404 ? "missing" : "failed";
        return {};
    }
    fs::create_directories(dir, ec);
    const bool fallback = !r.header("X-Voice-Fallback").empty();
    if (fallback && !standIn) {
        log::info("music", "Sidecar's backup voice said the line (its graphics card was busy): not used, so the voice stays the same");
        if (why) *why = "standIn";
        return {};
    }
    const fs::path out = fallback ? dir / ("fallback-" + key + ".wav") : file;
    {
        std::ofstream f(out, std::ios::binary);
        f.write(r.body.data(), static_cast<std::streamsize>(r.body.size()));
        if (!f) return {};
    }
    if (fallback) return out.string();
    // Keep the newest 40 MB.
    std::vector<std::pair<fs::file_time_type, fs::path>> files;
    for (const auto& e : fs::directory_iterator(dir, ec))
        if (e.is_regular_file(ec)) files.emplace_back(e.last_write_time(ec), e.path());
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    uintmax_t total = 0;
    for (const auto& [t, f] : files) {
        total += fs::file_size(f, ec);
        if (total > 40ull * 1024 * 1024) fs::remove(f, ec);
    }
    return file.string();
}

std::shared_ptr<const sonic::SoundMap> Core::soundMap(const std::string& accountId) {
    std::lock_guard<std::mutex> g(soundMutex_);
    if (const auto it = soundMaps_.find(accountId); it != soundMaps_.end()) return it->second;
    std::shared_ptr<const sonic::SoundMap> map;
    if (!config_.dataDir.empty() && config_.dataDir != ":memory:") {
        std::ifstream in(std::filesystem::path(config_.dataDir) / "sound" / (fnvHex(accountId) + ".bin"), std::ios::binary);
        if (in) {
            const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            if (auto m = sonic::SoundMap::parse(bytes)) map = std::make_shared<const sonic::SoundMap>(std::move(*m));
        }
    }
    soundMaps_[accountId] = map;
    return map;
}

} // namespace firefin
