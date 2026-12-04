// The video commands: open a film or episode, control it, change its tracks, and the Profile's playback
// settings. See docs/core-commands.md.
#include "finstack/core.hpp"
#include "finstack/error.hpp"
#include "finstack/log.hpp"
#include "params.hpp"

namespace finstack {

using namespace params;

namespace {

constexpr const char* kSettingsKey = "video.settings";

} // namespace

VideoPlayer& Core::videoPlayer() {
    std::lock_guard<std::mutex> lock(videoMutex_);
    if (!videoPlayer_) {
        if (!VideoPlayer::available()) throw Error(ErrorCode::Unsupported, "This build has no video player");
        VideoHost host;
        host.item = [this](const std::string& accountId, const std::string& itemId) {
            Open o = open(accountId);
            MediaItem item = o.connector->item(o.session, itemId);
            item.accountId = accountId;
            return item;
        };
        host.playbackInfo = [this](const std::string& accountId, const PlaybackRequest& request) {
            Open o = open(accountId);
            return o.connector->playbackInfo(o.session, request);
        };
        host.report = [this](const std::string& accountId, const PlaybackReport& report) {
            Open o = open(accountId);
            o.connector->report(o.session, report);
        };
        // The episode after this one in the show's order; specials only follow specials.
        host.nextEpisode = [this](const std::string& accountId, const MediaItem& episode) -> std::optional<MediaItem> {
            if (episode.seriesId.empty()) return std::nullopt;
            Open o = open(accountId);
            auto eps = o.connector->episodes(o.session, episode.seriesId, "");
            for (size_t i = 0; i < eps.size(); i++) {
                if (eps[i].id != episode.id) continue;
                for (size_t j = i + 1; j < eps.size(); j++) {
                    if (episode.parentIndex != 0 && eps[j].parentIndex == 0) continue;
                    eps[j].accountId = accountId;
                    return eps[j];
                }
                break;
            }
            return std::nullopt;
        };
        host.openStream = [this](const std::string& url, const Headers& headers) { return openStream(url, headers); };
        host.emit = [this](const std::string& type, const Json& data) { emit(type, data); };
        VideoOptions options;
        options.videoOutput = config_.videoOutput;
        options.audioOutput = config_.audioOutput;
        options.configDir = config_.videoDir;
        videoPlayer_ = std::make_unique<VideoPlayer>(std::move(host), std::move(options));
        videoPlayer_->setSettings(VideoSettings::fromJson(getSetting(kSettingsKey, Json::object())));
        if (videoWindow_) videoPlayer_->setWindow(videoWindow_, videoWidth_, videoHeight_);
    }
    return *videoPlayer_;
}

void Core::setVideoWindow(int64_t window, int width, int height) {
    std::lock_guard<std::mutex> lock(videoMutex_);
    videoWindow_ = window;
    videoWidth_ = width;
    videoHeight_ = height;
    if (videoPlayer_) videoPlayer_->setWindow(window, width, height);
}

void Core::pauseVideo() {
    VideoPlayer* v = nullptr;
    {
        std::lock_guard<std::mutex> lock(videoMutex_);
        v = videoPlayer_.get();
    }
    if (v) v->pause();
}

void Core::registerVideoCommands() {
    commands_["video.open"] = [this](const Json& p) {
        VideoOpen o;
        o.accountId = requireString(p, "accountId");
        o.itemId = requireString(p, "itemId");
        o.mediaSourceId = optString(p, "mediaSourceId");
        o.startMs = optInt(p, "startMs", 0);
        o.audioIndex = static_cast<int>(optInt(p, "audioIndex", -1));
        o.subtitleIndex = static_cast<int>(optInt(p, "subtitleIndex", -1));
        VideoPlayer& v = videoPlayer();
        pauseMusic();  // one thing plays at a time
        v.open(o);
        return v.state();
    };
    commands_["video.state"] = [this](const Json&) { return videoPlayer().state(); };
    commands_["video.pause"] = [this](const Json&) {
        videoPlayer().pause();
        return videoPlayer().state();
    };
    commands_["video.resume"] = [this](const Json&) {
        pauseMusic();
        videoPlayer().resume();
        return videoPlayer().state();
    };
    commands_["video.toggle"] = [this](const Json&) {
        videoPlayer().toggle();
        return videoPlayer().state();
    };
    commands_["video.seek"] = [this](const Json& p) {
        VideoPlayer& v = videoPlayer();
        int64_t to = optInt(p, "positionMs", 0);
        if (p.contains("offsetMs")) to = v.state().value("positionMs", int64_t{0}) + optInt(p, "offsetMs", 0);
        v.seek(to);
        return v.state();
    };
    commands_["video.setAudio"] = [this](const Json& p) {
        videoPlayer().setAudio(static_cast<int>(requireInt(p, "index")));
        return videoPlayer().state();
    };
    commands_["video.setSubtitle"] = [this](const Json& p) {
        videoPlayer().setSubtitle(static_cast<int>(requireInt(p, "index")));
        return videoPlayer().state();
    };
    commands_["video.setSpeed"] = [this](const Json& p) {
        videoPlayer().setSpeed(optDouble(p, "speed", 1.0));
        return videoPlayer().state();
    };
    commands_["video.setSubtitleDelay"] = [this](const Json& p) {
        videoPlayer().setSubtitleDelay(optInt(p, "ms", 0));
        return videoPlayer().state();
    };
    commands_["video.setFit"] = [this](const Json& p) {
        videoPlayer().setFit(requireString(p, "fit"));
        return videoPlayer().state();
    };
    commands_["video.skipSegment"] = [this](const Json&) {
        if (!videoPlayer().skipSegment()) throw Error(ErrorCode::NotFound, "There's nothing to skip here");
        return videoPlayer().state();
    };
    commands_["video.playNext"] = [this](const Json&) {
        if (!videoPlayer().playNext()) throw Error(ErrorCode::NotFound, "There's no next episode");
        return videoPlayer().state();
    };
    commands_["video.stop"] = [this](const Json&) {
        videoPlayer().stop();
        return videoPlayer().state();
    };

    // ---- the playback settings (Profile)
    commands_["video.settings.get"] = [this](const Json&) {
        return VideoSettings::fromJson(getSetting(kSettingsKey, Json::object())).toJson();
    };
    commands_["video.settings.set"] = [this](const Json& p) {
        // Only what's given changes.
        Json merged = VideoSettings::fromJson(getSetting(kSettingsKey, Json::object())).toJson();
        if (p.is_object())
            for (auto it = p.begin(); it != p.end(); ++it) merged[it.key()] = it.value();
        const VideoSettings s = VideoSettings::fromJson(merged);
        setSetting(kSettingsKey, s.toJson());
        VideoPlayer* v = nullptr;
        {
            std::lock_guard<std::mutex> lock(videoMutex_);
            v = videoPlayer_.get();
        }
        if (v) v->setSettings(s);
        return s.toJson();
    };
}

} // namespace finstack
