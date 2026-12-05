// The first-run picker, as the Sonica app has it: which familiar genres your library has, and which well-known
// artists play them. Artists count as well known with at least kMinFans Deezer fans (the music analyzer looks them
// up), or, with no number, a real amount of them in the library. The picks feed For You (music.taste.*).
#pragma once

#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "finstack/json.hpp"

namespace finstack::taste_picker {

constexpr int kMinFans = 3000;      // Deezer undercounts electronic artists, so it's kept low
constexpr double kMinShare = 0.3;   // share of an artist's songs that must be in a genre for them to play it

// A song as the picker needs it.
struct Song {
    std::string artist;                 // the album artist, else the first credited artist
    std::string albumId;
    std::vector<std::string> families;  // genre_families ids, strongest first
};

struct Artist {
    std::string name, key;
    int songs = 0, albums = 0;
    std::optional<int> fans;  // 0: Deezer doesn't know them
    std::unordered_map<std::string, int> familySongs;
    std::string albumId;      // their biggest album, for a picture when the artist has none
    // What they play from MusicBrainz (strongest first): when known, they're listed only under these.
    std::vector<std::string> families;

    bool known() const;
    long long weight() const;
    bool plays(const std::string& family) const;
    std::string mainFamily() const;
};

// Latin letters without their accents ("Beyoncé" → "Beyonce"); letters with none to take off (Æ, ß…) dropped.
std::string foldAccents(const std::string& s);

// An artist name for matching: no accents, case, leading "the" or punctuation (the same as the analyzer's
// popularity script, so its fan counts line up).
std::string normName(const std::string& name);

// Whose song this is: the album artist, else the first credited artist; empty for compilations.
std::string artistOf(const std::string& albumArtist, const std::string& artists);

// priors: family shares by normName (from MusicBrainz), when known.
std::vector<Artist> artists(const std::vector<Song>& songs, const std::unordered_map<std::string, int>& fans,
                            const std::unordered_map<std::string, std::map<std::string, double>>& priors = {});

struct GenreChoice {
    std::string family;
    int songs = 0;
    std::vector<const Artist*> artists;  // most popular first
};

// Genres with at least minArtists well-known artists in them, biggest first.
std::vector<GenreChoice> genreChoices(const std::vector<Artist>& artists, size_t minArtists = 3);

// Well-known artists who play any of the genres, most popular first, taking turns between the genres.
std::vector<const Artist*> artistChoices(const std::vector<Artist>& artists, const std::vector<std::string>& genres,
                                         size_t limit = 60);

// Well-known artists whose name contains the query, names that start with it first.
std::vector<const Artist*> searchArtists(const std::vector<Artist>& artists, const std::string& query, size_t limit = 30);

// The most popular well-known artists, when no genre was picked.
std::vector<const Artist*> topArtists(const std::vector<Artist>& artists, size_t limit = 60);

} // namespace finstack::taste_picker
