// For You: the taste model and the mixes, as the Sonica app makes them without the PC (music.forYou, music.mix,
// music.radio, music.taste).
#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "finstack/json.hpp"

namespace finstack::mixes {

// A song as the mixes need it, from the library copy.
struct Song {
    std::string id, name, artist, artistKey, albumId, genre;  // genre: the first genre, lowercase
    std::vector<std::string> genres;                         // every genre, lowercase
    std::vector<std::string> families;                       // genre families, the main one first
    std::string pickKey;                                     // taste_picker::normName of the artist
    std::string added;                                       // ISO 8601, sorts as text
    int year = 0;
    int plays = 0;
    bool favorite = false;
    double bpm = -1, energy = -1;                            // the analyzer's, -1 when unmeasured
};

// One entry of the listening log.
struct Listen {
    std::string songId;
    long long at = 0;
    int64_t playedMs = 0, durationMs = 0;
    bool skipped = false;
};

// What the mixes are made from (MusicLibrary::mixInputs fills it).
struct Inputs {
    std::vector<Song> songs;
    std::vector<Listen> listens;  // oldest first
    std::set<std::string> disliked, blockedArtists;
    std::vector<std::string> recent;  // played lately, newest first
};

// The phone's local time, which names the daylist and seeds the shuffles.
struct Clock {
    long long nowSec = 0;
    int hour = 0, dow = 1, dayOfYear = 0, year = 2026;  // dow: 1 = Monday
    static Clock now();
};

struct Taste {
    std::unordered_map<std::string, double> song, artist, genre;  // genre: by family, share of the positive total × 10
    std::set<std::string> avoid, blockedArtists;
    int listens = 0;
    // The first-run picker's picks: genre family ids in the order picked, and artists as taste_picker::normName.
    std::vector<std::string> pickedGenres;
    std::set<std::string> pickedArtists;

    // Plays add (1 when most of the song was heard, else 0.4), skips take away 1, both halved every 90 days;
    // favourites +3, the server's play counts a little; blocked songs -6 and left out, as are songs skipped twice
    // in the last 30 days. Artists and genres add up their songs.
    static Taste build(const std::vector<Song>& songs, const std::vector<Listen>& listens,
                       const std::set<std::string>& disliked, const std::set<std::string>& blockedArtists, long long nowSec);
    bool avoided(const Song& s) const;
    double score(const Song& s) const;
    // For the taste page: listens, liked, leftOut, the top 12 artists and 8 genres.
    Json summary(const std::unordered_map<std::string, std::string>& artistNames,
                 const std::unordered_map<std::string, std::string>& songNames) const;
};

struct Mix {
    std::string id, kind, title, subtitle;
    std::string c1, c2;  // a genre mix's colours, else empty
    std::vector<std::string> songIds;
};

// The For You mixes, in the page's order. recentIds: songs played lately, newest first.
std::vector<Mix> forYou(const std::vector<Song>& songs, const Taste& taste, const std::vector<Listen>& listens,
                        const std::vector<std::string>& recentIds, const Clock& clock);

// Song radio: the seed, then up to 49 like it (same artist, genre, era, tempo and energy), at most 6 by the seed's
// artist and 3 by any other.
std::vector<std::string> radio(const std::vector<Song>& songs, const Taste& taste, const std::string& seedId,
                               uint32_t randomSeed);

std::string artistKeyOf(const std::string& name);
std::vector<std::string> genresOf(const std::string& pipeList);

} // namespace finstack::mixes
