#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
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
    int volume = -1;               // 0..100; -1 when not told
    // What plays after it (music): the queue around it in play order as (item id, entry id), and its own entry.
    // Sent when it changes, so another device can carry the queue on; empty when unchanged or not known.
    std::vector<std::pair<std::string, std::string>> queue;
    std::string entryId;
    bool shuffle = false;
    std::string repeat;            // "off", "all", "one"; "" when not told
};

// Another app signed in as this user (a PC, a TV, a browser tab), as the server's list of sessions has it.
struct RemoteSession {
    std::string id;                // the server's id for the session: what commands are sent to
    std::string deviceId;
    std::string deviceName;        // "Andy's PC"
    std::string client;            // "Finstack", "Jellyfin Web", ...
    std::string clientVersion;
    bool canControl = false;       // it takes play, pause, next, seek and "play these" from here
    bool canPlayAudio = false;     // it can be sent music
    bool canPlayVideo = false;
    std::string lastActive;        // ISO 8601
    std::optional<MediaItem> nowPlaying;
    bool paused = false;
    int64_t positionMs = 0;        // where it was at positionAt
    std::string positionAt;        // ISO 8601: its last report of playback ("" when unknown)
    int volume = -1;               // 0..100
    bool shuffle = false;
    std::string repeat;            // "off", "all", "one"
    std::vector<std::string> queue;  // item ids in the order they play (often just what's playing)
    int queueIndex = -1;           // the one playing, in queue
};

Json toJson(const PlaybackInfo& p);
Json toJson(const MediaSegment& s);

} // namespace finstack
