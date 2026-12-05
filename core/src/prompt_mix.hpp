// A playlist from a sentence, as the Sonica app makes it: "chill 90s hip hop for studying", "an hour of upbeat
// songs like Daft Punk, no metal" or "sad songs I haven't heard in a while". It runs on the device and nothing is
// sent anywhere: it picks out moods, genres from the library, artists, decades and years, tempo, length, favourites
// and history, and things to leave out; any other words are looked for in titles, albums and genres. With the PC's
// sound map, songs are also matched by how they sound (the PC hears the sentence and turns it into a point on the
// map; see captions() and heard()).
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "sonic.hpp"

namespace finstack::prompt_mix {

// The same song the sound map uses (the app's MixSong): id, title, artist, albumArtist, album, genres with the genre
// family ids added, year, durationMs, addedAt, bpm (0 unknown), energy (-1 unknown), plays, favorite, lastPlayedAt,
// taste.
using Song = sonic::Song;

// first..last, both included.
struct Range {
    int first = 0, last = 0;
    bool contains(int v) const { return v >= first && v <= last; }
    bool operator==(const Range&) const = default;
};

// What was understood from a sentence.
struct Query {
    std::string text;                         // the sentence, trimmed
    std::vector<std::string> moods;           // mood ids: chill, hype, party, focus, night, feelgood, sad, romantic, workout, sleep, rock, rap
    std::vector<std::string> genres;          // normalized genre words, the library's or well-known ones
    std::vector<std::string> likeArtists;     // the library's spelling ("like Daft Punk")
    std::vector<std::string> onlyArtists;     // the library's spelling ("only Slayer", "by Muse")
    std::optional<Range> years, bpm;          // bpm 125..300 is "fast", 0..95 "slow"
    std::vector<std::string> exclude;         // "no metal", "without drake": normalized words
    bool favorites = false, unplayed = false, forgotten = false, mostPlayed = false, recentlyAdded = false;
    std::optional<int> songs, minutes;        // "20 songs", "an hour of"
    std::vector<std::string> keywords;        // any other words, looked for in titles, albums and genres
    bool closest = false;                     // set by the caller when make() found nothing that really fit
    bool heard = false;                       // set by the caller when make() matched songs by how they sound

    // What was understood, for showing under the playlist ("chill • 1990s • hip hop • about 60 min").
    std::string summary() const;
};

// Reads a sentence. genres and artists are the names in the library, so they can be recognized (for the artists,
// each song's main artist and each of its ", "-separated artists).
Query parse(const std::string& text, const std::vector<std::string>& genres, const std::vector<std::string>& artists);

// The describing part of a sentence, for the sound map: lengths, history ("haven't heard in a while"), "no ..."
// parts and filler words taken out. "make me an hour of chill 90s hip hop for studying, no drake" ->
// "chill 90s hip hop for studying". Empty when nothing describing is left ("my favorites").
std::string describe(const std::string& text);

// What to ask the PC to hear (POST /sound/text, main then excludes in one list): the description as two or three
// full-sentence captions (the sound model understands captions better than bare words), and one caption per "no
// ..." part. main is empty when there's nothing to describe.
struct Captions {
    std::vector<std::string> main, excludes;
};
Captions captions(const std::string& text, const Query& q);

// The PC's answer for captions() split up: the sentence (the main captions' points averaged) and the "no ..."
// parts. vectors are in the order they were asked for; an empty answer gives no sentence.
struct Heard {
    std::optional<std::vector<float>> text;
    std::vector<std::vector<float>> excludes;
};
Heard heard(const Captions& c, const std::vector<std::vector<float>>& vectors);

// The genre families (genre_families ids) a genre word asks for: "edm" is all of electronic dance music, "house"
// just house.
std::vector<std::string> familiesOf(const std::string& word);

// The songs picked, whether they really match (false: nothing did, so these are the closest), and whether they
// were matched by how they sound.
struct Result {
    std::vector<std::string> ids;
    bool exact = true;
    bool heard = false;
};

// The playlist for q from songs. nowSec is the current time; seed varies each make ("make again" gives another
// mix). With the sound map: text is the sentence as the PC heard it (null when the PC couldn't be asked) and
// excludes the "no ..." parts, heard the same way (see heard()); points with the wrong number of dimensions are
// left out. Songs the listener blocked should already be out of songs (or have taste -100).
Result make(const Query& q, const std::vector<Song>& songs, long long nowSec, uint32_t seed,
            const sonic::SoundMap* map = nullptr, const std::vector<float>* text = nullptr,
            const std::vector<std::vector<float>>& excludes = {});

// A name for the playlist: the sentence, tidied ("Chill 90s hip hop for studying"), "My mix" when empty.
std::string title(const std::string& text);

} // namespace finstack::prompt_mix
