// What songs sound like, from the sound map the PC makes (CLAP2, see the companion's sound.py): every song is a
// point in a space where songs that sound alike are close, and where a sentence ("dark rainy night drive") can be
// placed too. Sonic radio, Sonic Adventure and smooth ordering, as the Sonica app has them, plus the radio modes
// that keep a queue going when it runs out.
//
// Only a Jellyfin library has a map, and only the Jellyfin server it was made from: song ids are that server's item
// ids (32 hex digits). Songs from anywhere else simply aren't on it.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace finstack::sonic {

// ---------------------------------------------------------------- songs

// A song as the sound map and the playlist makers need it (the Sonica app's MixSong). prompt_mix uses the same one.
struct Song {
    std::string id;                   // the library's song id
    std::string title;
    std::string artist;               // every credited artist, "A, B" as the server lists them
    std::string albumArtist;          // empty when unknown
    std::string album;
    std::vector<std::string> genres;  // the song's own tags, then the genre family ids it was filed under
    int year = 0;
    int64_t durationMs = 0;
    long long addedAt = 0;            // added to the library, seconds since 1970 (0 if unknown)
    int bpm = 0;                      // measured tempo, 0 if not measured
    float energy = -1;                // measured energy 0..1, -1 if not measured
    int plays = 0;
    bool favorite = false;
    long long lastPlayedAt = 0;       // seconds since 1970, 0 if never
    float taste = 0;                  // how much the listener likes it: about -5..+8, 0 unknown, -100 "don't play this"

    // The album artist, or the artist when there's none.
    const std::string& mainArtist() const;
};

// Lowercase, with punctuation as spaces and single spaces: letters, digits, "&" and "'" stay (and "’" becomes
// "'"). Every match, mix and sentence goes through this, so "Sigur Rós — Post-Rock!" is "sigur rós post rock".
std::string norm(std::string_view s);

// True when phrase is in text as whole words (both already normalized).
bool containsWords(std::string_view text, std::string_view phrase);

// One name for every copy of a song: the artist and the title without brackets, " - ..." parts, "Part II" vs
// "Pt. 2" differences or feature credits, so the album version, the live version and the compilation copy count
// as one song.
std::string songIdentity(std::string_view artist, std::string_view title);
std::string identity(const Song& s);

// Tracks that are talking, not music (skits, "track by track" commentary, interviews, a cappellas), by these
// words in the title.
const std::vector<std::string>& talkWords();
bool isTalk(const Song& s);

// Drops later copies of the same song (see songIdentity).
std::vector<const Song*> distinctSongs(const std::vector<const Song*>& list);

// The length of a string as the Sonica app counts it (UTF-16 units), so sorting by length and cutting titles
// short come out the same.
size_t u16len(std::string_view s);

// ---------------------------------------------------------------- random numbers

// Seeded random numbers that come out the same on every platform: std::mt19937 is fully specified, but the
// standard distributions and std::shuffle aren't, so these are written out.
class Random {
public:
    explicit Random(uint32_t seed) : gen_(seed) {}
    double nextDouble();       // 0 <= x < 1
    float nextFloat();         // 0 <= x < 1
    int nextInt(int bound);    // 0 <= x < bound (bound > 0)

    // Kotlin's shuffled(): from the last element down, each swapped with a random one at or before it.
    template <class T>
    void shuffle(std::vector<T>& v) {
        for (size_t i = v.size(); i > 1; i--) std::swap(v[i - 1], v[static_cast<size_t>(nextInt(static_cast<int>(i)))]);
    }

private:
    std::mt19937 gen_;
};

// ---------------------------------------------------------------- the sound map

// One point (kept as bytes with a scale) per song, plus the points of a few dozen descriptions ("chill", "sad",
// "metal"...) so moods and styles work without asking the PC. Read-only once parsed, so it can be shared between
// threads (tagScores() works its numbers out once, under a lock).
class SoundMap {
public:
    // Reads the PC's vectors.bin ("JWS1", little-endian): version 1, song count, dimensions (1..4096), description
    // count; each description as a u16 name length, the UTF-8 name and its floats; then each song as its 16-byte
    // Jellyfin id, a float scale and one signed byte per dimension. Nothing if it isn't one or is cut short.
    static std::optional<SoundMap> parse(std::string_view bytes);

    SoundMap(SoundMap&&) noexcept;
    SoundMap& operator=(SoundMap&&) noexcept;
    ~SoundMap();

    int dim() const { return dim_; }
    int size() const { return static_cast<int>(scales_.size()); }

    // The row of a song id (32 hex digits; "jf:" keys and ids with dashes or capitals work too), or -1.
    int row(std::string_view id) const;

    // How close a song is to a point of dim() numbers (about -1..1; the points are unit length).
    float dot(int row, const std::vector<float>& v) const;
    // How alike two songs sound (about -1..1).
    float sim(int a, int b) const;
    std::vector<float> vector(int row) const;

    // How much each song (by row) fits a point, in standard deviations from the library's average: 0 is typical,
    // 1 clearly more than most, 2 one of the strongest. Comparing songs this way works much better than raw
    // closeness, which differs a lot between descriptions.
    std::vector<float> zScores(const std::vector<float>& v) const;

    // The descriptions in the file's order, a description's point, and its zScores worked out once (null when the
    // map has no such description). The pointers stay valid as long as the map.
    const std::vector<std::string>& tagNames() const { return tagNames_; }
    const std::vector<float>* tag(const std::string& name) const;
    const std::vector<float>* tagScores(const std::string& name) const;

    static std::vector<float> normalize(const std::vector<float>& v);
    // The (weighted) average of several points, as a unit-length point; nothing when there are none.
    static std::optional<std::vector<float>> average(const std::vector<std::vector<float>>& vs,
                                                     const std::vector<float>& weights = {});

private:
    SoundMap();
    struct Cache;

    int dim_ = 0;
    std::unordered_map<std::string, int> rows_;  // id -> row
    std::vector<int8_t> q_;
    std::vector<float> scales_;
    std::vector<std::string> tagNames_;
    std::vector<std::vector<float>> tagPoints_;
    std::unique_ptr<Cache> cache_;
};

// ---------------------------------------------------------------- Sonic

// Songs that sound like seeds (song ids; the last ones count most), best fits first but varied: no artist twice in
// a row, at most two songs per artist in every ten, nothing that sounds like a copy of one already picked, and
// ordered so each song flows into the next. avoid: ids not to use (already queued, just played). Other copies of
// the seeds (live versions, the compilation copy) don't count as songs like them. Empty when no seed is on the map.
std::vector<std::string> radio(const SoundMap& map, const std::vector<Song>& songs, const std::vector<std::string>& seeds,
                               const std::set<std::string>& avoid, int size, uint32_t seed);

// Moves songs so the same artist never plays twice in a row (when there's anyone else to put between), keeping the
// order otherwise.
std::vector<std::string> separate(std::vector<std::string> ids, const std::function<std::string(const std::string&)>& artistOf);

// A path from one song to another that changes a little at a time, like Plexamp's Sonic Adventure: each step is the
// song closest to a point a bit further along the way that also sounds like the step before. steps: how many
// steps, 0 to go by how far apart the two sound (6 to 24). Returns ids from `from` to `to` (both included), or
// nothing if either isn't on the map or they're the same song.
std::vector<std::string> adventure(const SoundMap& map, const std::vector<Song>& songs, const std::string& from,
                                   const std::string& to, int steps = 0, const std::set<std::string>& avoid = {});

// Orders songs so each flows into the next (the closest-sounding song next), starting near `after` if it's on the
// map. Songs not on the map keep their order at the end; fewer than three on it and nothing moves.
std::vector<std::string> flow(const SoundMap& map, const std::vector<std::string>& ids, const std::string& after = {});

// How alike two songs sound, 0..100 ("92% alike"), or nothing when either isn't on the map.
std::optional<int> likeness(const SoundMap& map, const std::string& a, const std::string& b);

// ---------------------------------------------------------------- radio modes

// What happens when the queue is about to run out. Off by default; the songs radio adds are marked, so "the
// original queue" is always the songs the listener chose.
struct RadioMode {
    std::string id, title, subtitle;
};

// sonic, similar, continuous, album, reshuffle, random.
const std::vector<RadioMode>& radioModes();
// A mode's title, "Off" for none.
std::string radioModeTitle(const std::string& id);

// What the radio modes choose from. The functions come from the library: song radio is mixes::radio (the seed
// first, then songs like it), sonic radio is radio() above with the sound map, the library's songs and the songs
// played lately added to avoid (empty without a map).
struct RadioInputs {
    std::vector<std::string> original;  // the queue the listener chose, radio's own songs left out
    std::string current;                // the song playing
    std::set<std::string> inQueue;      // ids already queued
    std::set<std::string> avoid;        // the taste model's "don't play" songs
    std::function<std::vector<std::string>(const std::string& seed)> songRadio;
    std::function<std::vector<std::string>(const std::vector<std::string>& seeds, const std::set<std::string>& avoid, int size)>
        sonicRadio;
    std::function<std::string(const std::string& id)> albumOf;                      // a song's album id
    std::function<std::vector<std::string>(const std::string& album)> albumSongs;  // in disc, track, title order
};

// The next songs to add for a mode:
//   sonic       sounds like the last three songs chosen and the one playing; without a map, like continuous
//   similar     like four of the songs chosen, eight each, mixed
//   continuous  like the song playing
//   album       the next two albums like this one, whole, that aren't queued yet
//   reshuffle   the chosen queue again in a new order, not starting with the song that just played
//   random      twenty picks from the chosen queue, never the same song twice in a row
// Never anything in avoid; nothing for an unknown mode.
std::vector<std::string> radioMore(const std::string& mode, const RadioInputs& in, uint32_t seed);

} // namespace finstack::sonic
