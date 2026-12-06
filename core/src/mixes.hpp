// For You: the taste model and the mixes, as the Sonica app makes them without the PC (music.forYou, music.mix,
// music.radio, music.taste, music.genreArtists).
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "finstack/json.hpp"

namespace finstack::sonic {
class SoundMap;
}

namespace finstack::mixes {

// A song as the mixes need it, from the library copy.
struct Song {
    std::string id, name, artist, artistKey, albumId, genre;  // genre: the first genre, lowercase
    std::vector<std::string> genres;                         // every genre, lowercase
    std::vector<std::string> families;                       // genre families, the main one first
    std::string pickKey;                                     // taste_picker::normName of the artist
    std::string added;                                       // ISO 8601, sorts as text
    std::string album;                                       // the album's name
    std::vector<std::string> withArtists;                    // the other credited artists (features), as artistKeyOf
    int year = 0;
    int plays = 0;
    int64_t durationMs = 0;
    bool favorite = false;
    bool albumFavorite = false;                              // its album is hearted
    int playlists = 0;                                       // how many of your playlists it's in
    double bpm = -1, energy = -1;                            // the analyzer's, -1 when unmeasured
};

// One entry of the listening log.
struct Listen {
    std::string songId;
    long long at = 0;
    int64_t playedMs = 0, durationMs = 0;
    bool skipped = false;
    std::string device;  // "" heard on this device, else the id of the device it came from (music.taste.sync)
};

// What the mixes are made from (MusicLibrary::mixInputs fills it).
struct Inputs {
    std::vector<Song> songs;
    std::vector<Listen> listens;  // oldest first
    std::set<std::string> disliked, blockedArtists;
    std::vector<std::string> recent;  // played lately, newest first
    std::set<std::string> favoriteArtists;      // hearted artists, as artistKeyOf
    std::map<std::string, long long> forgiven;  // songs let back in after being left out for skips: since when
    std::vector<std::vector<std::string>> playlists;  // the songs of each of your playlists
    // The library's artists by artistKeyOf: their id and picture, for the pages that open them.
    std::unordered_map<std::string, std::pair<std::string, std::string>> artistIds;
};

// The phone's local time, which names the daylist and seeds the shuffles.
struct Clock {
    long long nowSec = 0;
    int hour = 0, dow = 1, dayOfYear = 0, year = 2026;  // dow: 1 = Monday
    long long nextSlot = 0;  // when the next four hours start (midnight, 4, 8, noon, 4 pm, 8 pm)
    static Clock now();
    // The four hours the mixes and the Genres page's artists change with.
    int slot() const { return (year * 1000 + dayOfYear) * 10 + hour / 4; }
};

// The parts of the day the daylist and the taste model know (0..5): late night, early morning, morning, afternoon,
// evening, night.
int dayPart(int hour);
// The local hour of a moment (seconds since 1970).
int localHour(long long at);

struct Taste {
    std::unordered_map<std::string, double> song, artist, genre;  // genre: by family, share of the positive total × 10
    // The same from the last couple of weeks (halved every 14 days instead of 90): what you're into lately.
    std::unordered_map<std::string, double> latelyArtist, latelyGenre;
    // What you play at each part of the day (dayPart): families as shares of that part's plays × 10, and artists.
    std::array<std::unordered_map<std::string, double>, 6> partGenre, partArtist;
    // Artists you play little or not at all that are close to the ones you like (learnNeighbours): about 0..1.5,
    // and why ("Sounds like X").
    std::unordered_map<std::string, double> mightLike;
    std::unordered_map<std::string, std::string> mightWhy;
    std::set<std::string> avoid, blockedArtists;
    std::set<std::string> skippedOut;  // left out for being skipped twice in 30 days (the rest of avoid is disliked)
    int listens = 0;
    // What went into it, for the taste page.
    struct Counts {
        int plays = 0, fullPlays = 0, skips = 0, favorites = 0, albumFavorites = 0, artistFavorites = 0,
            inPlaylists = 0, serverPlays = 0, disliked = 0;
        double minutes = 0;
    } counts;
    // The first-run picker's picks: genre family ids in the order picked, and artists as taste_picker::normName.
    std::vector<std::string> pickedGenres;
    std::set<std::string> pickedArtists;

    // A play adds 0.4 to 1 by how much of the song was heard (1 from 80%), plus 0.1 a minute heard (at most 0.6);
    // a skip takes away 1; both halved every 90 days (every 14 for "lately"). Favourite songs +3, songs on a
    // favourite album +1, songs in your playlists +1 (+1.5 in two or more), the server's play counts a little (plays
    // from other apps); disliked songs -6 and left out, as are songs skipped twice in the last 30 days (until let
    // back in). Artists and genres add up their songs; favourite artists +4.
    static Taste build(const Inputs& in, long long nowSec);
    // Fills mightLike: artists sharing your favourite genres, sounding like the ones you like (with the sound map),
    // played in the same sittings as them, in the same playlists, or on songs with them.
    void learnNeighbours(const Inputs& in, const sonic::SoundMap* map);
    bool avoided(const Song& s) const;
    double score(const Song& s) const;
    // The score with what you play at this hour counting a little more.
    double scoreAt(const Song& s, int hour) const;
    // For the taste page (music.taste, see docs/core-commands.md). deviceNames: the other devices' names by id.
    Json summary(const Inputs& in, const std::unordered_map<std::string, std::string>& deviceNames) const;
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

// Artists for the Genres page: the "Artists for you" row (up to rowSize) and up to perGenre for each genre family,
// from the ones you like and might like (the library's biggest when there aren't enough), a different set every
// four hours (see docs/core-commands.md, music.genreArtists).
Json genreArtists(const Inputs& in, const Taste& taste, const Clock& clock, size_t rowSize = 12, size_t perGenre = 3);

std::string artistKeyOf(const std::string& name);
std::vector<std::string> genresOf(const std::string& pipeList);

} // namespace finstack::mixes
