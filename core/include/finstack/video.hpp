#pragma once

// The video player: films and episodes played through libmpv. The core owns everything about playing (which
// file and tracks to ask the server for, reading the file through the app's own HTTP, telling the server how
// it's going, skipping intros, finding the next episode); a platform only gives it somewhere to draw (a window,
// or on Android a Surface) and draws its own controls from the state.
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "finstack/json.hpp"
#include "finstack/playback.hpp"
#include "finstack/stream.hpp"

namespace finstack {

// The Profile's playback settings (setting "video.settings").
struct VideoSettings {
    int64_t maxBitrate = 0;               // bits per second; 0 = no limit
    std::string audioLanguage;            // "eng"; "" = the file's own default
    std::string subtitleMode = "default"; // "default" (the server's choice), "always", "forced", "off"
    std::string subtitleLanguage;         // for "always"; "" = the audio's language, else the first
    double subtitleScale = 1.0;           // 0.5 to 3
    std::string skipIntro = "ask";        // intros and recaps: "ask" (a button), "auto", "off"
    bool autoplayNext = true;             // the next episode starts after a short countdown
    bool hardwareDecoding = true;

    static VideoSettings fromJson(const Json& j);
    Json toJson() const;
};

// The tracks to start with. Requested indexes win; -1 = choose by the settings; for subtitles -2 = none.
struct TrackChoice {
    int audio = -1;
    int subtitle = -1;  // -1: none
};
TrackChoice chooseTracks(const MediaSource& source, const VideoSettings& settings, int requestedAudio,
                         int requestedSubtitle);

// What the player needs from the rest of the core. Called from the player's own threads as well as the caller's.
struct VideoHost {
    std::function<MediaItem(const std::string& accountId, const std::string& itemId)> item;
    std::function<PlaybackInfo(const std::string& accountId, const PlaybackRequest& request)> playbackInfo;
    std::function<void(const std::string& accountId, const PlaybackReport& report)> report;
    // The episode after this one, if there is one.
    std::function<std::optional<MediaItem>(const std::string& accountId, const MediaItem& episode)> nextEpisode;
    std::function<std::unique_ptr<ByteStream>(const std::string& url, const Headers& headers)> openStream;
    std::function<void(const std::string& type, const Json& data)> emit;
};

struct VideoOptions {
    std::string videoOutput = "auto";   // "auto": draws into the window it's given; "null": never draws (tests)
    std::string audioOutput = "default";  // "null": no sound card (tests)
    std::string configDir;  // holds subtitle fonts (subfont.ttf is the fallback) where there's no fontconfig
};

struct VideoOpen {
    std::string accountId;
    std::string itemId;
    std::string mediaSourceId;  // "" = the server's choice
    int64_t startMs = 0;
    int audioIndex = -1;        // -1 = by the settings
    int subtitleIndex = -1;     // -1 = by the settings, -2 = none
};

class VideoPlayer {
public:
    // False in builds without libmpv: the constructor then throws Unsupported.
    static bool available();

    VideoPlayer(VideoHost host, VideoOptions options);
    ~VideoPlayer();
    VideoPlayer(const VideoPlayer&) = delete;
    VideoPlayer& operator=(const VideoPlayer&) = delete;

    void setSettings(const VideoSettings& settings);
    VideoSettings settings() const;

    // Asks the server how to play it and starts. Throws when the server won't (the state stays as it was).
    void open(const VideoOpen& request);
    void pause();
    void resume();
    void toggle();
    void seek(int64_t positionMs);
    // A server index from the state's track lists; -1 turns subtitles off.
    void setAudio(int index);
    void setSubtitle(int index);
    void setSpeed(double speed);
    void setSubtitleDelay(int64_t ms);
    void setFit(const std::string& fit);  // "fit" (all of the picture), "fill" (the screen, cropped), "stretch"
    // To the end of the intro (or recap, credits...) playing now. False when none is.
    bool skipSegment();
    // Plays the next episode from its start. False when there's none.
    bool playNext();
    // Stops, tells the server, and forgets the item.
    void stop();

    // Where to draw: a native window (Android: a jobject global reference to a Surface), 0 for none. The size
    // is the window's in pixels. While there's none the video keeps playing, unseen.
    void setWindow(int64_t window, int width, int height);

    Json state() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace finstack
