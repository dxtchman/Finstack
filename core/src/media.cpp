// The server-neutral item model as JSON, and the connector calls a server type doesn't have.
#include "finstack/media.hpp"

#include <array>
#include <utility>

#include "finstack/connector.hpp"
#include "finstack/error.hpp"
#include "finstack/playback.hpp"

namespace finstack {
namespace {

constexpr std::array<std::pair<ItemType, const char*>, 13> kTypes{{
    {ItemType::Movie, "movie"},
    {ItemType::Series, "series"},
    {ItemType::Season, "season"},
    {ItemType::Episode, "episode"},
    {ItemType::BoxSet, "boxset"},
    {ItemType::Person, "person"},
    {ItemType::MusicAlbum, "album"},
    {ItemType::MusicArtist, "artist"},
    {ItemType::Audio, "track"},
    {ItemType::Playlist, "playlist"},
    {ItemType::MusicVideo, "music_video"},
    {ItemType::Video, "video"},
    {ItemType::Folder, "folder"},
}};

constexpr std::array<std::pair<SortBy, const char*>, 13> kSorts{{
    {SortBy::Name, "name"},
    {SortBy::DateAdded, "dateAdded"},
    {SortBy::Year, "year"},
    {SortBy::PremiereDate, "premiereDate"},
    {SortBy::Rating, "rating"},
    {SortBy::CriticRating, "criticRating"},
    {SortBy::Runtime, "runtime"},
    {SortBy::DatePlayed, "datePlayed"},
    {SortBy::PlayCount, "playCount"},
    {SortBy::Random, "random"},
    {SortBy::Album, "album"},
    {SortBy::Artist, "artist"},
    {SortBy::Index, "index"},
}};

void putString(Json& j, const char* key, const std::string& v) {
    if (!v.empty()) j[key] = v;
}

void putInt(Json& j, const char* key, long long v, long long unset = -1) {
    if (v != unset) j[key] = v;
}

void putStrings(Json& j, const char* key, const std::vector<std::string>& v) {
    if (!v.empty()) j[key] = v;
}

const char* streamKindId(MediaStream::Kind k) {
    switch (k) {
    case MediaStream::Kind::Video: return "video";
    case MediaStream::Kind::Audio: return "audio";
    case MediaStream::Kind::Subtitle: return "subtitle";
    case MediaStream::Kind::Other: return "other";
    }
    return "other";
}

Error unsupported(const char* what) {
    return Error(ErrorCode::Unsupported, std::string("This server type can't ") + what + " yet");
}

} // namespace

const char* itemTypeId(ItemType t) {
    for (const auto& [type, id] : kTypes)
        if (type == t) return id;
    return "unknown";
}

ItemType itemTypeFromId(const std::string& id) {
    for (const auto& [type, name] : kTypes)
        if (id == name) return type;
    return ItemType::Unknown;
}

const char* sortById(SortBy s) {
    for (const auto& [sort, id] : kSorts)
        if (sort == s) return id;
    return "name";
}

std::optional<SortBy> sortByFromId(const std::string& id) {
    for (const auto& [sort, name] : kSorts)
        if (id == name) return sort;
    return std::nullopt;
}

const char* playMethodId(PlayMethod m) {
    switch (m) {
    case PlayMethod::DirectPlay: return "DirectPlay";
    case PlayMethod::DirectStream: return "DirectStream";
    case PlayMethod::Transcode: return "Transcode";
    }
    return "DirectPlay";
}

Json toJson(const UserData& u) {
    Json j{{"played", u.played}, {"favorite", u.favorite}, {"positionMs", u.positionMs}, {"playCount", u.playCount}};
    if (u.playedPercent > 0) j["playedPercent"] = u.playedPercent;
    putInt(j, "unplayedCount", u.unplayedCount);
    putString(j, "lastPlayed", u.lastPlayed);
    return j;
}

Json toJson(const MediaStream& s) {
    Json j{{"kind", streamKindId(s.kind)}, {"index", s.index}};
    putString(j, "codec", s.codec);
    putString(j, "language", s.language);
    putString(j, "title", s.title);
    putString(j, "displayTitle", s.displayTitle);
    if (s.isDefault) j["default"] = true;
    if (s.isForced) j["forced"] = true;
    if (s.isExternal) j["external"] = true;
    if (s.isHearingImpaired) j["hearingImpaired"] = true;
    putString(j, "deliveryUrl", s.deliveryUrl);
    putInt(j, "channels", s.channels, 0);
    putInt(j, "width", s.width, 0);
    putInt(j, "height", s.height, 0);
    putInt(j, "bitDepth", s.bitDepth, 0);
    putInt(j, "bitrate", s.bitrate, 0);
    putString(j, "videoRange", s.videoRange);
    putString(j, "videoRangeType", s.videoRangeType);
    return j;
}

Json toJson(const MediaSource& s) {
    Json streams = Json::array();
    for (const auto& st : s.streams) streams.push_back(toJson(st));
    Json j{{"id", s.id}, {"streams", streams}};
    putString(j, "name", s.name);
    putString(j, "container", s.container);
    putInt(j, "size", s.size, 0);
    putInt(j, "bitrate", s.bitrate, 0);
    putInt(j, "runtimeMs", s.runtimeMs, 0);
    putInt(j, "defaultAudioIndex", s.defaultAudioIndex);
    putInt(j, "defaultSubtitleIndex", s.defaultSubtitleIndex);
    return j;
}

Json toJson(const MediaItem& m) {
    Json j{{"accountId", m.accountId}, {"id", m.id}, {"type", itemTypeId(m.type)}, {"name", m.name}};
    putString(j, "originalTitle", m.originalTitle != m.name ? m.originalTitle : "");
    putString(j, "sortName", m.sortName);
    putString(j, "overview", m.overview);
    putString(j, "tagline", m.tagline);
    putInt(j, "year", m.year, 0);
    putString(j, "premiereDate", m.premiereDate);
    putString(j, "endDate", m.endDate);
    putString(j, "status", m.status);
    putString(j, "officialRating", m.officialRating);
    if (m.communityRating > 0) j["communityRating"] = m.communityRating;
    if (m.criticRating > 0) j["criticRating"] = m.criticRating;
    putInt(j, "runtimeMs", m.runtimeMs, 0);
    putStrings(j, "genres", m.genres);
    putStrings(j, "studios", m.studios);
    putString(j, "seriesId", m.seriesId);
    putString(j, "seriesName", m.seriesName);
    putString(j, "seasonId", m.seasonId);
    putString(j, "seasonName", m.seasonName);
    putInt(j, "index", m.index);
    putInt(j, "indexEnd", m.indexEnd);
    putInt(j, "parentIndex", m.parentIndex);
    putInt(j, "childCount", m.childCount);
    putInt(j, "itemCount", m.itemCount);
    if (m.isFolder) j["isFolder"] = true;
    putString(j, "collectionType", m.collectionType);
    putString(j, "albumId", m.albumId);
    putString(j, "album", m.album);
    putString(j, "albumArtist", m.albumArtist);
    if (!m.artists.empty()) {
        Json a = Json::array();
        for (const auto& r : m.artists) a.push_back(Json{{"id", r.id}, {"name", r.name}});
        j["artists"] = a;
    }
    if (!m.albumArtists.empty()) {
        Json a = Json::array();
        for (const auto& r : m.albumArtists) a.push_back(Json{{"id", r.id}, {"name", r.name}});
        j["albumArtists"] = a;
    }
    if (m.normalizationGain) j["normalizationGain"] = *m.normalizationGain;
    putString(j, "playlistItemId", m.playlistItemId);
    putString(j, "mediaType", m.mediaType);
    putString(j, "container", m.container);
    putString(j, "dateCreated", m.dateCreated);
    j["userData"] = toJson(m.userData);

    Json images = Json::object();
    putString(images, "primary", m.images.primary);
    putString(images, "backdrop", m.images.backdrop);
    putString(images, "thumb", m.images.thumb);
    putString(images, "logo", m.images.logo);
    putString(images, "seriesPrimary", m.images.seriesPrimary);
    j["images"] = images;
    if (m.images.primaryAspect > 0) j["primaryAspect"] = m.images.primaryAspect;

    if (!m.people.empty()) {
        Json people = Json::array();
        for (const auto& p : m.people) {
            Json pj{{"id", p.id}, {"name", p.name}};
            putString(pj, "role", p.role);
            putString(pj, "type", p.type);
            putString(pj, "image", p.image);
            people.push_back(pj);
        }
        j["people"] = people;
    }
    if (!m.mediaSources.empty()) {
        Json sources = Json::array();
        for (const auto& s : m.mediaSources) sources.push_back(toJson(s));
        j["mediaSources"] = sources;
    }
    if (!m.chapters.empty()) {
        Json chapters = Json::array();
        for (const auto& c : m.chapters) chapters.push_back(Json{{"startMs", c.startMs}, {"name", c.name}});
        j["chapters"] = chapters;
    }
    putStrings(j, "trailerUrls", m.trailerUrls);
    return j;
}

Json toJson(const ItemPage& page) {
    Json items = Json::array();
    for (const auto& i : page.items) items.push_back(toJson(i));
    return Json{{"items", items}, {"total", page.total}, {"start", page.start}};
}

Json toJson(const MediaSegment& s) {
    return Json{{"type", s.type}, {"startMs", s.startMs}, {"endMs", s.endMs}};
}

Json toJson(const PlaybackInfo& p) {
    Json segments = Json::array();
    for (const auto& s : p.segments) segments.push_back(toJson(s));
    Json j{{"itemId", p.itemId},
           {"mediaSourceId", p.mediaSourceId},
           {"playSessionId", p.playSessionId},
           {"method", playMethodId(p.method)},
           {"container", p.container},
           {"runtimeMs", p.runtimeMs},
           {"streamStartMs", p.streamStartMs},
           {"audioIndex", p.audioIndex},
           {"subtitleIndex", p.subtitleIndex},
           {"source", toJson(p.source)},
           {"segments", segments}};
    return j;
}

// ---------------------------------------------------------------- what a server type can't do (yet)

bool Connector::quickConnectEnabled(const ServerInfo&) { return false; }
QuickConnectCode Connector::quickConnectStart(const ServerInfo&) { throw unsupported("use Quick Connect"); }
bool Connector::quickConnectCheck(const ServerInfo&, const std::string&) { throw unsupported("use Quick Connect"); }
SignInResult Connector::quickConnectSignIn(const ServerInfo&, const std::string&) {
    throw unsupported("use Quick Connect");
}
ItemPage Connector::items(const Session&, const ItemQuery&) { throw unsupported("list items"); }
MediaItem Connector::item(const Session&, const std::string&) { throw unsupported("show items"); }
std::vector<MediaItem> Connector::resume(const Session&, int, bool) { throw unsupported("list what's in progress"); }
std::vector<MediaItem> Connector::nextUp(const Session&, int, const std::string&) { throw unsupported("list next up"); }
std::vector<MediaItem> Connector::latest(const Session&, const std::string&, int) { throw unsupported("list the latest"); }
std::vector<MediaItem> Connector::seasons(const Session&, const std::string&) { throw unsupported("list seasons"); }
std::vector<MediaItem> Connector::episodes(const Session&, const std::string&, const std::string&) {
    throw unsupported("list episodes");
}
std::vector<MediaItem> Connector::similar(const Session&, const std::string&, int) { return {}; }
std::vector<std::string> Connector::genres(const Session&, const std::string&, const std::vector<ItemType>&) {
    return {};
}
UserData Connector::setPlayed(const Session&, const std::string&, bool) { throw unsupported("mark items played"); }
UserData Connector::setFavorite(const Session&, const std::string&, bool) { throw unsupported("keep favourites"); }
std::vector<MediaItem> Connector::playlists(const Session&, bool) { return {}; }
std::vector<MediaItem> Connector::playlistItems(const Session&, const std::string&) {
    throw unsupported("open playlists");
}
std::string Connector::createPlaylist(const Session&, const std::string&, const std::vector<std::string>&) {
    throw unsupported("make playlists");
}
void Connector::addToPlaylist(const Session&, const std::string&, const std::vector<std::string>&) {
    throw unsupported("change playlists");
}
void Connector::removeFromPlaylist(const Session&, const std::string&, const std::vector<std::string>&) {
    throw unsupported("change playlists");
}
void Connector::deletePlaylist(const Session&, const std::string&) { throw unsupported("delete playlists"); }
std::string Connector::lyrics(const Session&, const std::string&) { return {}; }
std::vector<MediaItem> Connector::instantMix(const Session&, const std::string&, int) { return {}; }
Headers Connector::companionHeaders(const Session&) { return {}; }
std::optional<std::string> Connector::serverPref(const Session&, const std::string&) { return std::nullopt; }
void Connector::setServerPref(const Session&, const std::string&, const std::string&) {}
std::optional<std::map<std::string, std::string>> Connector::serverPrefs(const Session&) { return std::nullopt; }
HttpResponse Connector::companion(const Session&, const std::string&, const Headers&, const std::string&,
                                  const std::string&, int) {
    HttpResponse r;
    r.status = 404;
    return r;
}
PlaybackInfo Connector::playbackInfo(const Session&, const PlaybackRequest&) { throw unsupported("play this"); }
std::optional<PlaybackInfo> Connector::directAudio(const Session&, const std::string&) { return std::nullopt; }
void Connector::report(const Session&, const PlaybackReport&) {}
std::vector<RemoteSession> Connector::sessions(const Session&) { throw unsupported("list other devices"); }
std::vector<RemoteSession> Connector::parseSessions(const Session&, const Json&) { return {}; }
void Connector::sessionCommand(const Session&, const std::string&, const std::string&, int64_t) {
    throw unsupported("control other devices");
}
void Connector::sessionPlay(const Session&, const std::string&, const std::vector<std::string>&, int, int64_t) {
    throw unsupported("play on other devices");
}
void Connector::reportCapabilities(const Session&) {}
std::string Connector::socketUrl(const Session&) { return {}; }
Headers Connector::socketHeaders(const Session&) { return {}; }

} // namespace finstack
