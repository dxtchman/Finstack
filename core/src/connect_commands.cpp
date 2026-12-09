// The Connect commands: the user's other devices, controlling them, carrying playback over to here or there, and
// what other devices ask of this one. See docs/core-commands.md.
#include <algorithm>

#include "connect.hpp"
#include "firefin/core.hpp"
#include "firefin/error.hpp"
#include "firefin/log.hpp"
#include "params.hpp"

namespace firefin {
namespace {

using namespace params;

const char* kTag = "connect";

// A number in a server's message, written as a number or as text; fallback when missing.
long long numberIn(const Json& j, const char* key, long long fallback = 0) {
    if (!j.is_object()) return fallback;
    const auto it = j.find(key);
    if (it == j.end()) return fallback;
    if (it->is_number()) return it->is_number_float() ? static_cast<long long>(it->get<double>()) : it->get<long long>();
    if (it->is_string()) {
        try {
            return std::stoll(it->get<std::string>());
        } catch (const std::exception&) {
        }
    }
    return fallback;
}

std::string textIn(const Json& j, const char* key) {
    if (!j.is_object()) return {};
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}

// Ids as the library copy keeps them (no dashes).
std::string plainId(std::string id) {
    if (id.size() == 36) id.erase(std::remove(id.begin(), id.end(), '-'), id.end());
    return id;
}

constexpr long long kTicksPerMs = 10000;

} // namespace

MusicPlayer* Core::musicPlayerIfAny() {
    std::lock_guard<std::mutex> lock(musicMutex_);
    return musicPlayer_.get();
}

VideoPlayer* Core::videoPlayerIfAny() {
    std::lock_guard<std::mutex> lock(videoMutex_);
    return videoPlayer_.get();
}

bool Core::playingHere() {
    if (VideoPlayer* v = videoPlayerIfAny(); v && v->state().value("playing", false)) return true;
    MusicPlayer* m = musicPlayerIfAny();
    return m && m->state().value("playing", false);
}

Json Core::selfDevice() {
    const bool phone = config_.platform == "android" || config_.platform == "ios";
    Json j{{"id", ""},          {"accountId", ""},  {"serverName", ""},  {"self", true},
           {"deviceId", identity_.deviceId}, {"name", identity_.deviceName}, {"client", identity_.clientName},
           {"version", identity_.clientVersion}, {"kind", phone ? "phone" : "computer"}, {"canControl", true},
           {"canPlay", true},   {"canPlayVideo", true}, {"item", nullptr}, {"video", false},
           {"playing", false},  {"paused", false},  {"positionMs", 0},   {"durationMs", 0},
           {"queueCount", 0},   {"queueIndex", -1}};
    if (VideoPlayer* v = videoPlayerIfAny()) {
        const Json s = v->state();
        if (s.value("active", false)) {
            j["item"] = s.value("item", Json());
            j["accountId"] = s.value("accountId", std::string());
            j["video"] = true;
            j["playing"] = s.value("playing", false);
            j["paused"] = !s.value("playing", false);
            j["positionMs"] = s.value("positionMs", Json(0));
            j["durationMs"] = s.value("durationMs", Json(0));
            return j;
        }
    }
    if (MusicPlayer* m = musicPlayerIfAny()) {
        const Json s = m->state();
        if (s.value("song", Json()).is_object()) {
            j["item"] = s["song"];
            j["accountId"] = s["song"].value("accountId", std::string());
            j["playing"] = s.value("playing", false);
            j["paused"] = !s.value("playing", false);
            j["positionMs"] = s.value("positionMs", Json(0));
            j["durationMs"] = s.value("durationMs", Json(0));
            j["queueCount"] = s.value("count", Json(0));
            j["queueIndex"] = s.value("index", Json(-1));
        }
    }
    return j;
}

// What another device asked of this one, through the server's socket.
void Core::applyRemote(const std::string& accountId, const std::string& type, const Json& data) {
    const auto run = [this](const std::string& method, const Json& p) {
        Json r = call(method, p);
        if (!r.value("ok", false)) {
            const Json err = r.value("error", Json::object());
            throw Error(err.value("code", std::string()) == "not_found" ? ErrorCode::NotFound : ErrorCode::Internal,
                        err.value("message", method + " failed"));
        }
        return r["result"];
    };
    VideoPlayer* video = videoPlayerIfAny();
    const bool onVideo = video && video->state().value("active", false);

    if (type == "Playstate") {
        const std::string command = textIn(data, "Command");
        const int64_t seekMs = numberIn(data, "SeekPositionTicks") / kTicksPerMs;
        log::info(kTag, "Another device asked for " + command);
        const std::string p = onVideo ? "video." : "music.";
        if (command == "Pause") run(p + "pause", Json::object());
        else if (command == "Unpause") run(p + "resume", Json::object());
        else if (command == "PlayPause") run(p + "toggle", Json::object());
        else if (command == "Stop") run(onVideo ? "video.pause" : "music.stop", Json::object());
        else if (command == "Seek") run(p + "seek", Json{{"positionMs", std::max<int64_t>(0, seekMs)}});
        else if (command == "NextTrack") run(onVideo ? "video.playNext" : "music.next", Json::object());
        else if (command == "PreviousTrack") {
            if (!onVideo) run("music.previous", Json::object());
        } else if (command == "Rewind" || command == "FastForward") {
            const int64_t step = command == "Rewind" ? -10000 : 30000;
            const Json state = run(p + "state", Json::object());
            run(p + "seek", Json{{"positionMs", std::max<int64_t>(0, state.value("positionMs", int64_t{0}) + step)}});
        }
        return;
    }

    if (type == "Play") {
        std::vector<std::string> ids;
        if (data.is_object() && data.contains("ItemIds") && data["ItemIds"].is_array())
            for (const auto& id : data["ItemIds"])
                if (id.is_string() && !id.get<std::string>().empty()) ids.push_back(plainId(id.get<std::string>()));
        if (ids.empty()) return;
        const std::string how = textIn(data, "PlayCommand").empty() ? "PlayNow" : textIn(data, "PlayCommand");
        int start = static_cast<int>(std::clamp<long long>(numberIn(data, "StartIndex"), 0, static_cast<long long>(ids.size()) - 1));
        const int64_t startMs = std::max<long long>(0, numberIn(data, "StartPositionTicks") / kTicksPerMs);
        log::info(kTag, "Another device asked to play " + std::to_string(ids.size()) + " (" + how + ")");
        if (how == "PlayNext" || how == "PlayLast") {
            run("music.queue.add", Json{{"accountId", accountId}, {"ids", ids}, {"next", how == "PlayNext"}});
            return;
        }
        if (how == "PlayInstantMix") {
            const std::string seed = ids[static_cast<size_t>(start)];
            ids.clear();
            for (const auto& s : run("music.instantMix", Json{{"accountId", accountId}, {"id", seed}}).value("songs", Json::array()))
                ids.push_back(s.value("id", std::string()));
            if (ids.empty()) return;
            start = 0;
        }
        try {
            run("music.play", Json{{"accountId", accountId}, {"ids", ids}, {"start", start}, {"startMs", startMs},
                                   {"shuffle", how == "PlayShuffle"}});
        } catch (const Error& e) {
            if (e.code() != ErrorCode::NotFound) throw;
            // Not songs: a film or an episode, which plays in the app's own player when it opens it.
            emit("connect.playVideo", Json{{"accountId", accountId}, {"itemId", ids[static_cast<size_t>(start)]},
                                           {"startMs", startMs}});
        }
        return;
    }

    if (type == "GeneralCommand") {
        const std::string name = textIn(data, "Name");
        const Json args = data.is_object() && data.contains("Arguments") ? data["Arguments"] : Json::object();
        log::info(kTag, "Another device asked for " + name);
        if (name == "SetVolume" || name == "VolumeUp" || name == "VolumeDown") {
            const double now = run("music.settings.get", Json::object()).value("volume", 1.0);
            double volume = name == "SetVolume" ? numberIn(args, "Volume", 100) / 100.0 : now + (name == "VolumeUp" ? 0.05 : -0.05);
            run("music.settings.set", Json{{"volume", std::clamp(volume, 0.0, 1.0)}});
        } else if (name == "SetShuffleQueue") {
            run("music.setShuffle", Json{{"on", textIn(args, "ShuffleMode") == "Shuffle"}});
        } else if (name == "SetRepeatMode") {
            const std::string mode = textIn(args, "RepeatMode");
            run("music.setRepeat", Json{{"mode", mode == "RepeatAll" ? "all" : mode == "RepeatOne" ? "one" : "off"}});
        }
    }
}

// Takes what another device is playing: the same song and queue, here, from where it is; then stops it there.
Json Core::playHere(const std::string& accountId, const std::string& sessionId) {
    const std::optional<RemoteSession> found = connect_->session(accountId, sessionId);
    if (!found) throw Error(ErrorCode::NotFound, "That device isn't there any more");
    const RemoteSession& s = *found;
    const std::string name = s.deviceName.empty() ? s.client : s.deviceName;
    if (!s.nowPlaying) throw Error(ErrorCode::NotFound, "Nothing is playing on " + name);
    const int64_t at = Connect::positionNow(s);
    const MediaItem& item = *s.nowPlaying;
    const bool video = item.mediaType == "Video" ||
                       (item.mediaType.empty() && (item.type == ItemType::Movie || item.type == ItemType::Episode ||
                                                   item.type == ItemType::Video));
    Json out;
    if (!video) {
        std::vector<std::string> ids = s.queue;
        int start = std::max(0, s.queueIndex);
        if (ids.empty()) ids = {item.id};
        std::vector<Json> songs = songsFor(accountId, Json{{"ids", ids}});
        if (songs.empty()) throw Error(ErrorCode::NotFound, "That song isn't on the server any more");
        // Songs that couldn't be found are left out: the one playing is found again by walking both lists.
        int index = 0;
        for (size_t i = 0, j = 0; i < ids.size() && j < songs.size(); i++) {
            if (songs[j].value("id", std::string()) != ids[i]) continue;
            if (static_cast<int>(i) <= start) index = static_cast<int>(j);
            j++;
        }
        pauseVideo();
        releaseDeck();
        MusicPlayer& player = musicPlayer();
        player.play(std::move(songs), index, false, at);
        if (const auto repeat = repeatFromId(s.repeat)) player.setRepeat(*repeat);
        out = player.state();
    } else {
        // A film or an episode: the app opens its player there (it needs the screen).
        MediaItem m = item;
        m.accountId = accountId;
        out = Json{{"video", Json{{"accountId", accountId}, {"itemId", item.id}, {"positionMs", at}, {"item", songJson(m)}}}};
    }
    bool stopped = false;
    if (s.canControl) {
        try {
            Open o = open(accountId);
            o.connector->sessionCommand(o.session, s.id, "stop", 0);
            stopped = true;
            connect_->commanded(accountId, s.id, "stop", 0);
        } catch (const Error& e) {
            log::warn(kTag, std::string("Couldn't stop it on ") + name + ": " + e.what());
        }
    }
    out["stoppedThere"] = stopped;
    out["device"] = name;
    log::info(kTag, "Took over what played on " + name);
    return out;
}

// Sends what plays here to another device (the queue around it, from where it is), then pauses it here.
Json Core::playThere(const std::string& accountId, const std::string& sessionId) {
    const std::optional<RemoteSession> found = connect_->session(accountId, sessionId);
    if (!found) throw Error(ErrorCode::NotFound, "That device isn't there any more");
    const RemoteSession& s = *found;
    const std::string name = s.deviceName.empty() ? s.client : s.deviceName;
    if (!s.canControl) throw Error(ErrorCode::Unsupported, name + " can't be sent anything from here");
    Open o = open(accountId);

    if (VideoPlayer* v = videoPlayerIfAny()) {
        const Json state = v->state();
        if (state.value("active", false)) {
            if (state.value("accountId", std::string()) != accountId)
                throw Error(ErrorCode::InvalidArgument, "What's playing here is from another server");
            o.connector->sessionPlay(o.session, s.id, {state.value("itemId", std::string())}, 0,
                                     state.value("positionMs", int64_t{0}));
            v->pause();
            connect_->commanded(accountId, s.id, "", 0);
            return Json{{"sent", 1}, {"device", name}};
        }
    }

    MusicPlayer* m = musicPlayerIfAny();
    const Json state = m ? m->state() : Json::object();
    const Json song = state.value("song", Json());
    if (!song.is_object()) throw Error(ErrorCode::NotFound, "Nothing is playing here");
    if (song.value("accountId", std::string()) != accountId || song.contains("streamUrl"))
        throw Error(ErrorCode::InvalidArgument, name + " can only play songs from its own server");
    // The queue around the song playing: what's from the same server, ten before it and up to 140 after.
    const Json queue = m->queue();
    const Json entries = queue.value("entries", Json::array());
    const std::string current = queue.value("current", std::string());
    int at = -1;
    for (size_t i = 0; i < entries.size(); i++)
        if (entries[i].value("entryId", std::string()) == current) at = static_cast<int>(i);
    std::vector<std::string> ids;
    int start = 0;
    const int from = std::max(0, at - 10), to = std::min(static_cast<int>(entries.size()), std::max(at, 0) + 140);
    for (int i = from; i < to; i++) {
        const Json& e = entries[static_cast<size_t>(i)].value("song", Json::object());
        if (e.value("accountId", std::string()) != accountId || e.contains("streamUrl")) continue;
        if (i == at) start = static_cast<int>(ids.size());
        ids.push_back(e.value("id", std::string()));
    }
    if (ids.empty()) ids = {song.value("id", std::string())};
    o.connector->sessionPlay(o.session, s.id, ids, start, state.value("positionMs", int64_t{0}));
    m->pause();
    connect_->commanded(accountId, s.id, "", 0);
    log::info(kTag, "Sent what played here to " + name);
    return Json{{"sent", static_cast<int64_t>(ids.size())}, {"device", name}};
}

void Core::registerConnectCommands() {
    // This app takes commands from other devices: on keeps the server's socket open; off only while something plays
    // here (and ten minutes after).
    commands_["connect.listen"] = [this](const Json& p) {
        connect_->listen(optBool(p, "on", true));
        return connect_->status();
    };
    // A screen shows the other devices: their list is kept fresh (connect.devices events) while on.
    commands_["connect.watch"] = [this](const Json& p) {
        connect_->watch(optBool(p, "on", true), optBool(p, "fast", false));
        return Json{{"watching", optBool(p, "on", true)}};
    };
    commands_["connect.devices"] = [this](const Json& p) { return connect_->devices(optBool(p, "refresh", false)); };
    commands_["connect.control"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        const std::string sessionId = requireString(p, "sessionId");
        const std::string command = requireString(p, "command");
        const int64_t positionMs = optInt(p, "positionMs", 0);
        Open o = open(accountId);
        o.connector->sessionCommand(o.session, sessionId, command, positionMs);
        connect_->commanded(accountId, sessionId, command, positionMs);
        return Json{{"sent", command}};
    };
    commands_["connect.playHere"] = [this](const Json& p) {
        return playHere(requireString(p, "accountId"), requireString(p, "sessionId"));
    };
    commands_["connect.playThere"] = [this](const Json& p) {
        return playThere(requireString(p, "accountId"), requireString(p, "sessionId"));
    };
    commands_["connect.status"] = [this](const Json&) { return connect_->status(); };
}

} // namespace firefin
