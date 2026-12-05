#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "finstack/json.hpp"

// What a server holds, in a form every connector produces and every screen reads: movies, shows, seasons,
// episodes, people, albums, artists, songs, playlists and folders. Screens never see a server's own format.
namespace finstack {

enum class ItemType {
    Movie,
    Series,
    Season,
    Episode,
    BoxSet,
    Person,
    MusicAlbum,
    MusicArtist,
    Audio,
    Playlist,
    MusicVideo,
    Video,
    Folder,
    Unknown,
};

const char* itemTypeId(ItemType t);  // "movie", "series", "season", "episode", "boxset", "person", "album", ...
ItemType itemTypeFromId(const std::string& id);

// One audio, video or subtitle track inside a file (or a subtitle file next to it).
struct MediaStream {
    enum class Kind { Video, Audio, Subtitle, Other } kind = Kind::Other;
    int index = -1;              // the server's index: what playback asks for
    std::string codec;           // "hevc", "eac3", "ass", "pgssub", ...
    std::string language;        // "eng"
    std::string title;           // the track's own title, if any
    std::string displayTitle;    // "English - Dolby Digital+ - 5.1 - Default"
    bool isDefault = false;
    bool isForced = false;
    bool isExternal = false;     // a subtitle file next to the video
    bool isHearingImpaired = false;
    std::string deliveryUrl;     // where an external subtitle can be fetched (absolute), when the server says
    int channels = 0;
    int width = 0;
    int height = 0;
    int bitDepth = 0;
    int64_t bitrate = 0;
    std::string videoRange;      // "SDR", "HDR"
    std::string videoRangeType;  // "SDR", "HDR10", "HDR10Plus", "DOVI", "HLG", ...
};

// One version of an item (a film can have a 4K and a 1080p file).
struct MediaSource {
    std::string id;
    std::string name;
    std::string container;       // "mkv", "mp4"
    int64_t size = 0;            // bytes
    int64_t bitrate = 0;         // bits per second
    int64_t runtimeMs = 0;
    int defaultAudioIndex = -1;
    int defaultSubtitleIndex = -1;
    std::vector<MediaStream> streams;
};

struct UserData {
    bool played = false;
    bool favorite = false;
    int64_t positionMs = 0;      // where to resume
    int playCount = 0;
    double playedPercent = 0;
    int unplayedCount = -1;      // series and seasons: episodes left; -1 when unknown
    std::string lastPlayed;      // ISO 8601
};

// Artwork, as absolute URLs ready to load ("" when there is none). Episodes and songs borrow their show's or
// album's artwork where they have none of their own.
struct ItemImages {
    std::string primary;         // poster, cover, episode still, photo of a person
    std::string backdrop;        // wide background art
    std::string thumb;           // a wide still with the title, for rows of wide cards
    std::string logo;            // the title as a transparent image
    std::string seriesPrimary;   // an episode's or season's show poster
    double primaryAspect = 0;    // width / height of primary; 0 when unknown
};

struct PersonRef {
    std::string id;
    std::string name;
    std::string role;            // "Ellen Ripley"
    std::string type;            // "Actor", "Director", "Writer", "Producer", ...
    std::string image;           // absolute URL, "" when none
};

struct NamedRef {
    std::string id;
    std::string name;
};

struct Chapter {
    int64_t startMs = 0;
    std::string name;
};

struct MediaItem {
    std::string accountId;
    std::string id;
    ItemType type = ItemType::Unknown;
    std::string name;
    std::string originalTitle;
    std::string sortName;
    std::string overview;
    std::string tagline;
    int year = 0;
    std::string premiereDate;    // ISO 8601
    std::string endDate;
    std::string status;          // series: "Continuing", "Ended"
    std::string officialRating;  // "PG-13"
    double communityRating = 0;  // 0..10
    double criticRating = 0;     // 0..100
    int64_t runtimeMs = 0;
    std::vector<std::string> genres;
    std::vector<std::string> studios;

    // Episodes and seasons
    std::string seriesId;
    std::string seriesName;
    std::string seasonId;
    std::string seasonName;
    int index = -1;              // episode number, season number, track number
    int indexEnd = -1;           // the last episode of a double episode
    int parentIndex = -1;        // season number of an episode, disc number of a song

    // Folders, series, seasons, albums, playlists
    int childCount = -1;
    int itemCount = -1;          // everything inside, recursively
    bool isFolder = false;
    std::string collectionType;  // libraries and folders: "movies", "tvshows", ...

    // Music
    std::string albumId;
    std::string album;
    std::string albumArtist;
    std::vector<NamedRef> artists;
    std::vector<NamedRef> albumArtists;
    std::optional<double> normalizationGain;  // dB, the server's loudness leveling for a song or album
    std::string playlistItemId;  // a song inside a playlist: its entry there (the same song can be in twice)

    std::string mediaType;       // "Video", "Audio", ""
    std::string container;
    std::string dateCreated;     // when it was added to the server
    UserData userData;
    ItemImages images;
    std::vector<PersonRef> people;
    std::vector<MediaSource> mediaSources;
    std::vector<Chapter> chapters;
    std::vector<std::string> trailerUrls;  // online trailers (YouTube and the like)
};

// How to sort a list of items.
enum class SortBy { Name, DateAdded, Year, PremiereDate, Rating, CriticRating, Runtime, DatePlayed, PlayCount, Random,
                    Album, Artist, Index };
const char* sortById(SortBy s);  // "name", "dateAdded", ...
std::optional<SortBy> sortByFromId(const std::string& id);

// One page of a library, a folder, a search or a person's work.
struct ItemQuery {
    std::string parentId;               // a library, folder, box set, season, playlist...
    std::vector<ItemType> types;        // empty: whatever is there
    bool recursive = true;
    SortBy sortBy = SortBy::Name;
    bool descending = false;
    std::optional<bool> played;         // true: watched only; false: unwatched only
    bool favoritesOnly = false;
    bool resumableOnly = false;
    std::vector<std::string> genres;
    std::vector<int> years;
    std::string search;                 // free text
    std::string nameStartsWith;         // "A": a letter of the alphabet scroller; "#" for digits and symbols
    std::string nameLessThan;           // only what sorts before this ("M": how many come before the M's)
    std::string personId;               // films and shows a person is in
    std::string artistId;               // albums and songs of an artist
    std::string albumId;
    std::vector<std::string> ids;       // exactly these items
    int start = 0;
    int limit = 100;
    bool details = false;               // also people, studios, media sources (costs more)
    bool lean = false;                  // only what a list needs (no overviews or counts), with more time to
                                        // answer: for copying a whole music library
    std::string changedSince;           // ISO 8601 UTC: only items saved since then (new or changed on the server)
    std::string userChangedSince;       // ISO 8601 UTC: only items whose favourite or play count changed since
    bool idsOnly = false;               // as little as the server allows (ids and names): for checking a copy
    bool grid = false;                  // a grid of posters: only the poster and what the card shows (faster)
};

struct ItemPage {
    std::vector<MediaItem> items;
    int total = 0;
    int start = 0;
};

Json toJson(const MediaItem& item);
Json toJson(const MediaStream& s);
Json toJson(const MediaSource& s);
Json toJson(const UserData& u);
Json toJson(const ItemPage& page);

// Milliseconds from a server's 100 ns ticks and back.
inline int64_t ticksToMs(int64_t ticks) { return ticks / 10000; }
inline int64_t msToTicks(int64_t ms) { return ms * 10000; }

} // namespace finstack
