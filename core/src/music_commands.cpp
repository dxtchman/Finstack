// The music commands: the library copy (sync, lists, details, search), the queue and the player, and the audio
// settings. See docs/core-commands.md.
#include <cctype>
#include <chrono>
#include <unordered_map>
#include <random>
#include <cmath>

#include "finstack/core.hpp"
#include "finstack/error.hpp"
#include "finstack/log.hpp"
#include "autoeq.hpp"
#include "lyrics.hpp"
#include "mixes.hpp"
#include "radio.hpp"
#include "sonica/dsp/eq_math.hpp"
#include "sound.hpp"
#include "palette.hpp"
#include "params.hpp"

namespace finstack {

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
        host.saveQueue = [this](const Json& saved) {
            try {
                setSetting(kQueueKey, saved);
            } catch (const std::exception& e) {
                log::warn("music", std::string("Couldn't save the queue: ") + e.what());
            }
        };
        musicPlayer_ = std::make_unique<MusicPlayer>(std::move(host), config_.audioOutput);
        musicPlayer_->setSettings(MusicSettings::fromJson(getSetting(kSettingsKey, Json::object())));
        musicPlayer_->restore(getSetting(kQueueKey, Json()));
    }
    return *musicPlayer_;
}

void Core::pauseMusic() {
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

void Core::registerMusicCommands() {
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
        const auto taste = mixes::Taste::build(in.songs, in.listens, in.disliked, in.blockedArtists, clock.nowSec);
        Json cards = Json::array();
        Json all = Json::object();
        for (const auto& m : mixes::forYou(in.songs, taste, in.listens, in.recent, clock)) {
            // Up to four covers for the card.
            std::vector<std::string> first(m.songIds.begin(), m.songIds.begin() + std::min<size_t>(4, m.songIds.size()));
            Json covers = Json::array();
            for (const auto& s : musicLibrary_->songsById(accountId, first))
                if (auto im = s.value("images", Json::object()).value("primary", std::string()); !im.empty()) covers.push_back(im);
            cards.push_back(Json{{"id", m.id}, {"kind", m.kind}, {"title", m.title}, {"subtitle", m.subtitle},
                                 {"count", static_cast<int64_t>(m.songIds.size())}, {"covers", covers}});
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
        const auto taste = mixes::Taste::build(in.songs, in.listens, in.disliked, in.blockedArtists, clock.nowSec);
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
        const auto taste = mixes::Taste::build(in.songs, in.listens, in.disliked, in.blockedArtists, mixes::Clock::now().nowSec);
        std::unordered_map<std::string, std::string> artistNames, songNames;
        for (const auto& s : in.songs) {
            artistNames.emplace(s.artistKey, s.artist);
            if (taste.avoid.count(s.id)) songNames[s.id] = s.name + " · " + s.artist;
        }
        return taste.summary(artistNames, songNames);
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
    commands_["music.playlists"] = [this](const Json& p) { return musicLibrary_->playlists(requireString(p, "accountId"), p); };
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
        return Json{{"colors", palette::pick(pixels)}};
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
        musicPlayer().play(std::move(songs), start, shuffle);
        return musicPlayer().state();
    };
    commands_["music.state"] = [this](const Json&) { return musicPlayer().state(); };
    commands_["music.pause"] = [this](const Json&) {
        musicPlayer().pause();
        return musicPlayer().state();
    };
    commands_["music.resume"] = [this](const Json&) {
        pauseVideo();
        musicPlayer().resume();
        return musicPlayer().state();
    };
    commands_["music.toggle"] = [this](const Json&) {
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
            req.headers = {{"User-Agent", "Finstack"}};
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
        req.headers = {{"User-Agent", "Finstack"}};
        HttpResponse r = http().send(req);
        if (!r.ok()) throw Error(r.answered() ? ErrorCode::NotFound : ErrorCode::Network, "Couldn't get that headphone's correction");
        auto profile = autoeq::parseParametric(e.name, e.source, r.body);
        if (!profile) throw Error(ErrorCode::Parse, "That headphone's correction has no filters");
        Json j = autoeq::toJson(*profile);
        j["on"] = true;
        return j;
    };
    // ---- the DJ: a set from today's daylist, every change blended, a line said as each song starts
    commands_["music.dj"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        if (!optBool(p, "on", true)) {
            musicPlayer().setDj(false);
            return musicPlayer().state();
        }
        mixes::Inputs in;
        musicLibrary_->mixInputs(accountId, in);
        const auto clock = mixes::Clock::now();
        const auto taste = mixes::Taste::build(in.songs, in.listens, in.disliked, in.blockedArtists, clock.nowSec);
        const auto all = mixes::forYou(in.songs, taste, in.listens, in.recent, clock);
        if (all.empty()) throw Error(ErrorCode::NotFound, "There's nothing for the DJ to play yet");
        // The daylist when there is one, else the first mix.
        const mixes::Mix* set = &all.front();
        for (const auto& m : all)
            if (m.kind == "daylist") set = &m;
        std::vector<Json> songs;
        for (const auto& s : musicLibrary_->songsById(accountId, set->songIds)) songs.push_back(s);
        if (songs.empty()) throw Error(ErrorCode::NotFound, "There's nothing for the DJ to play yet");
        pauseVideo();
        musicPlayer().setDj(true);
        musicPlayer().play(std::move(songs), 0, false);
        const int h = clock.hour;
        const std::string hello = h < 5 ? "Up late? Let's keep it going." : h < 12 ? "Good morning." : h < 17 ? "Good afternoon." : "Good evening.";
        // "daylist • mellow indie Friday evening" → "mellow indie Friday evening".
        const std::string mark = "• ";
        const size_t at = set->title.find(mark);
        const std::string what = at == std::string::npos ? set->title : set->title.substr(at + mark.size());
        emit("music.dj.say", Json{{"text", hello + " Here's a set for your " + what + "."}});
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
    commands_["radio.play"] = [this](const Json& p) {
        if (!p.contains("station") || !p["station"].is_object()) throw Error(ErrorCode::InvalidArgument, "Which station?");
        Json station = p["station"];
        if (station.value("streamUrl", std::string()).empty()) throw Error(ErrorCode::InvalidArgument, "That station has no address");
        station["radio"] = true;
        pauseVideo();
        musicPlayer().play({station}, 0, false);
        return musicPlayer().state();
    };
    // The visualizer: called many times a second while now playing shows.
    commands_["music.spectrum"] = [this](const Json& p) {
        return Json{{"bands", musicPlayer().spectrum(static_cast<int>(std::clamp<long long>(optInt(p, "bands", 48), 1, 128)))}};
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

} // namespace finstack

namespace finstack {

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
    return Json{{"bars", bars.empty() ? Json(nullptr) : Json(bars)}};
}

// The music analyzer's analysis.json (tempo, energy, beats and where each waveform is), when the server offers it
// to signed-in users. Asked for with the last ETag, so an unchanged file costs one small answer.
void Core::syncAnalysis(Open& o) {
    const std::string key = "music.analysis." + o.account.id;
    Json kept = getSetting(key, Json::object());
    Headers extra;
    if (const std::string etag = kept.value("etag", std::string()); !etag.empty()) extra.emplace_back("If-None-Match", etag);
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
                             {"songs", songs}});
        log::info("music", "The music analyzer's results: " + std::to_string(songs) + " songs");
    } catch (const std::exception& e) {
        log::warn("music", std::string("Couldn't read the music analyzer's results: ") + e.what());
    }
}

} // namespace finstack
