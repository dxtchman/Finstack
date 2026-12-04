// The music commands: the library copy (sync, lists, details, search), the queue and the player, and the audio
// settings. See docs/core-commands.md.
#include <chrono>

#include "finstack/core.hpp"
#include "finstack/error.hpp"
#include "finstack/log.hpp"
#include "params.hpp"

namespace finstack {

using namespace params;

namespace {

constexpr const char* kSettingsKey = "music.settings";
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
            return o.connector->playbackInfo(o.session, req);
        };
        host.report = [this](const std::string& accountId, const PlaybackReport& r) {
            Open o = open(accountId);
            o.connector->report(o.session, r);
        };
        host.played = [this](const std::string& accountId, const std::string& itemId) {
            musicLibrary_->played(accountId, itemId);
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
        // The playlists come along; a problem there doesn't spoil the library copy.
        if (only.empty()) {
            try {
                musicLibrary_->syncPlaylists(*o.connector, o.session, accountId);
            } catch (const Error& e) {
                log::warn("music", std::string("Couldn't copy the playlists: ") + e.what());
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
