// Lyrics: LRC reading and the LRCLIB lookup. Used by the music commands (music.lyrics).
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "finstack/http.hpp"
#include "finstack/json.hpp"

namespace finstack::lyrics {

// Where a timed word starts: a byte position in the line's text, and when.
struct Cue {
    int pos = 0;
    int64_t timeMs = 0;
};

// One line: timeMs is -1 for lyrics with no timings.
struct Line {
    int64_t timeMs = -1;
    std::string text;
    std::vector<Cue> cues;
};

// True when the text has line timings, so it can follow the song.
bool isTimed(const std::string& text);

// Reads LRC: line timings (several per line allowed), <mm:ss.xx> word timings, [offset:±ms], HTML entities.
// Credits lyric sites mix in ("Lyrics by …") are left out. Untimed text comes back line by line with -1.
std::vector<Line> parse(const std::string& text);
Json toJson(const std::vector<Line>& lines);

// Jellyfin's /Audio/{id}/Lyrics answer as LRC ("" when it has none).
std::string fromJellyfin(const Json& answer);

// LRCLIB's lyrics for a song: timed if any copy of the same recording (within 5 seconds) is timed, else just the
// words, else "". Throws Error on network trouble, so the caller can try again later rather than remember "none".
std::string fromLrclib(HttpTransport& http, const std::string& title, const std::string& artist,
                       const std::string& albumArtist, const std::string& album, int64_t durationMs);

} // namespace finstack::lyrics
