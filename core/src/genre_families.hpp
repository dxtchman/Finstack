// Familiar genres that messy tags are sorted into, as the Sonica app does it, for the Genres list, For You, the DJ
// and the first-run picker. Real libraries have tags like "West Coast Hip Hop", "Dubstep;Electronic" and
// "Dance-Pop", and whole-album lists like "Dance;Dance-Pop;Drum And Bass;Electro House;…" on every song, so
// showing tags as they are makes a mess.
#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace finstack::genres {

struct Family {
    std::string id, name;
    uint32_t c1, c2;  // the tile's gradient, 0xAARRGGBB
    std::vector<std::string> words;
};

const std::vector<Family>& all();
const Family* family(const std::string& id);

// A tag lowercased with "&" spelled out and runs of spaces as one, so "Drum & Bass" and "drum and bass" match.
std::string normTag(const std::string& tag);

// The separate tags in a genre field ("|", ";", "/" or ",").
std::vector<std::string> splitTags(const std::string& field);

// The families one tag belongs to: a family word it is exactly, else the longest family word it ends with
// ("west coast hip hop" is hip-hop, "dance-pop" is pop, "pop rap" is rap and not pop).
std::set<std::string> ofTag(const std::string& tag);

// A song for classify(): its key, main artist and genre field (tags joined by any of the separators).
struct SongTags {
    std::string key, artist, field;
};

// What an artist plays, family: share (adding up to 1), from somewhere better than the files' tags (MusicBrainz's
// voted genres). Keyed by the artist name lowercased, as SongTags::artist.
using Priors = std::unordered_map<std::string, std::map<std::string, double>>;

// Each song's families, strongest first, with how strongly: its own tags (specific ones count more than broad
// ones like "Rock", a whole album's pasted list less), steadied by what the artist plays: their prior when there is
// one (counting for more than the tags), else what the artist's songs are tagged overall.
std::unordered_map<std::string, std::vector<std::pair<std::string, double>>> classify(const std::vector<SongTags>& songs,
                                                                                      const Priors& priors = {});

// Family shares from weighted tags (MusicBrainz's genres and their vote counts).
std::map<std::string, double> sharesOf(const std::vector<std::pair<std::string, double>>& tags);

// The main family plus up to two more nearly as strong (at least 60% of it), from classify()'s ranking.
std::vector<std::string> familiesOf(const std::vector<std::pair<std::string, double>>& ranked);

// "#ff232526" style colour for JSON.
std::string colour(uint32_t argb);

} // namespace finstack::genres
