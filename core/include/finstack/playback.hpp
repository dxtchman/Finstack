#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "finstack/http.hpp"
#include "finstack/media.hpp"

// Playing something from a server: how to get it (PlaybackInfo) and telling the server how it's going
// (PlaybackReport), so Continue watching, Next up and play counts stay right on every device.
namespace finstack {

enum class PlayMethod { DirectPlay, DirectStream, Transcode };
const char* playMethodId(PlayMethod m);  // "DirectPlay", "DirectStream", "Transcode": Jellyfin's own names

struct PlaybackRequest {
    std::string itemId;
    std::string mediaSourceId;     // "" = the server's choice
    int audioIndex = -1;           // -1 = the file's default
    int subtitleIndex = -1;        // -1 = the file's default, -2 = none
    int64_t startMs = 0;
    int64_t maxBitrate = 0;        // bits per second; 0 = no limit (direct play whenever the file allows)
    bool video = true;             // false for music
};

// A segment the player can offer to skip (Jellyfin 10.10+ media segments).
struct MediaSegment {
    std::string type;              // "Intro", "Outro", "Recap", "Preview", "Commercial"
    int64_t startMs = 0;
    int64_t endMs = 0;
};

struct PlaybackInfo {
    std::string itemId;
    std::string mediaSourceId;
    std::string playSessionId;
    PlayMethod method = PlayMethod::DirectPlay;
    std::string url;               // absolute
    Headers headers;               // what the stream request needs (the sign-in)
    std::string container;
    int64_t runtimeMs = 0;
    int64_t streamStartMs = 0;     // a transcode that starts part-way: positions in the stream add this
    int audioIndex = -1;           // what plays first
    int subtitleIndex = -1;        // -1 none
    MediaSource source;            // its tracks
    std::vector<MediaSegment> segments;
};

struct PlaybackReport {
    enum class Event { Start, Progress, Pause, Unpause, Seek, Stop };
    Event event = Event::Progress;
    std::string itemId;
    std::string mediaSourceId;
    std::string playSessionId;
    PlayMethod method = PlayMethod::DirectPlay;
    int64_t positionMs = 0;
    bool paused = false;
    int audioIndex = -1;
    int subtitleIndex = -1;
    bool audioOnly = false;        // music
};

Json toJson(const PlaybackInfo& p);
Json toJson(const MediaSegment& s);

} // namespace finstack
