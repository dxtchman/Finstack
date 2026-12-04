// The music libraries copied into the database. A sync reads a whole library from the server (albums, album
// artists, songs, 200 at a time) and replaces the copy in one transaction, so a failed sync leaves the old copy.
#include <algorithm>
#include <chrono>
#include <future>
#include <map>
#include <thread>

#include "finstack/error.hpp"
#include "finstack/log.hpp"
#include "finstack/media.hpp"
#include "finstack/music.hpp"
#include "params.hpp"

namespace finstack {

namespace {

// Small enough pages that a slow server (thousands of songs on a NAS) answers each in time.
constexpr int kPage = 200;

std::string text(const Database::Row& r, size_t i) { return i < r.size() && r[i] ? *r[i] : std::string(); }

long long integer(const Database::Row& r, size_t i) {
    const std::string s = text(r, i);
    try {
        return s.empty() ? 0 : std::stoll(s);
    } catch (const std::exception&) {
        return 0;
    }
}

Json parsed(const std::string& s) {
    try {
        return Json::parse(s);
    } catch (const std::exception&) {
        return Json::object();
    }
}

/** A LIKE pattern matching text anywhere, with the user's %, _ and \ taken literally. */
std::string likeAnywhere(const std::string& s) {
    std::string out = "%";
    for (char c : s) {
        if (c == '%' || c == '_' || c == '\\') out += '\\';
        out += c;
    }
    return out + "%";
}

std::string sortName(const MediaItem& m) { return m.sortName.empty() ? m.name : m.sortName; }

/** One page, asked again once when the server didn't answer in time or stumbled (a busy server often does). */
// A page with no answer (a phone changing networks, a server busy for a moment) is asked for again after a
// pause, three more times with longer pauses, before the copy gives up.
ItemPage pageWithRetry(Connector& c, const Session& s, const ItemQuery& q, std::chrono::milliseconds delay) {
    constexpr int kAttempts = 4;
    for (int attempt = 1;; attempt++) {
        try {
            return c.items(s, q);
        } catch (const Error& e) {
            const bool worthAgain =
                e.code() == ErrorCode::Network || (e.code() == ErrorCode::Http && e.httpStatus() >= 500);
            if (!worthAgain || attempt == kAttempts) throw;
            log::info("music", "Page at " + std::to_string(q.start) + " got no answer (" + e.what() +
                                   "), asking again");
            std::this_thread::sleep_for(delay);
            delay *= 2;
        }
    }
}

// Pages asked for at the same time after the first. Over the internet each page waits on a round trip and the
// server's own work, so a big library copies several times faster this way; four keeps the server comfortable.
constexpr int kParallelPages = 4;

template <class Fn>
void forEachPage(Connector& c, const Session& s, ItemQuery q, std::chrono::milliseconds delay, Fn&& fn) {
    q.start = 0;
    q.limit = kPage;
    q.lean = true;
    // The first page says how many there are; the rest are asked for kParallelPages at a time, handed on in order.
    ItemPage first = pageWithRetry(c, s, q, delay);
    const int total = first.total;
    int next = static_cast<int>(first.items.size());
    const bool more = !first.items.empty() && next < total;
    fn(first);
    if (!more) return;
    while (next < total) {
        std::vector<std::future<ItemPage>> batch;
        for (int i = 0; i < kParallelPages && next < total; i++, next += kPage) {
            ItemQuery pq = q;
            pq.start = next;
            batch.push_back(std::async(std::launch::async, [&c, &s, pq, delay] { return pageWithRetry(c, s, pq, delay); }));
        }
        bool shortPage = false;
        std::exception_ptr failure;
        for (auto& f : batch) {
            try {
                ItemPage page = f.get();
                if (failure) continue;
                if (static_cast<int>(page.items.size()) < kPage) shortPage = true;
                fn(page);
            } catch (...) {
                if (!failure) failure = std::current_exception();
            }
        }
        if (failure) std::rethrow_exception(failure);
        // The library shrank while copying: what came back is all there is.
        if (shortPage) break;
    }
}

/** The rows of a list query, as item JSON, with the total and where it starts. */
Json pageOf(Database& db, const std::string& from, const std::string& where, std::vector<Database::Param> params,
            const std::string& order, const Json& p) {
    const int start = std::max(0, static_cast<int>(params::optInt(p, "start", 0)));
    const int limit = std::clamp(static_cast<int>(params::optInt(p, "limit", 100)), 1, 1000);
    const auto count = db.query("SELECT COUNT(*) FROM " + from + " WHERE " + where, params);
    params.emplace_back(static_cast<int64_t>(limit));
    params.emplace_back(static_cast<int64_t>(start));
    const auto rows = db.query("SELECT json FROM " + from + " WHERE " + where + " ORDER BY " + order +
                                   " LIMIT ? OFFSET ?",
                               params);
    Json items = Json::array();
    for (const auto& r : rows) items.push_back(parsed(text(r, 0)));
    return Json{{"items", items}, {"total", count.empty() ? 0 : integer(count[0], 0)}, {"start", start}};
}

Json listOf(Database& db, const std::string& sql, const std::vector<Database::Param>& params) {
    Json items = Json::array();
    for (const auto& r : db.query(sql, params)) items.push_back(parsed(text(r, 0)));
    return items;
}

} // namespace

Json songJson(const MediaItem& song) {
    Json j = toJson(song);
    for (const char* heavy : {"overview", "people", "mediaSources", "chapters", "trailerUrls", "studios", "tagline"})
        j.erase(heavy);
    return j;
}

MusicLibrary::Counts MusicLibrary::sync(Connector& connector, const Session& session, const std::string& accountId,
                                        const std::string& libraryId,
                                        const std::function<void(int, int)>& progress) {
    std::vector<MediaItem> artists, albums, songs;
    ItemQuery q;
    q.parentId = libraryId;
    q.recursive = true;
    q.sortBy = SortBy::Name;

    q.types = {ItemType::MusicArtist};
    forEachPage(connector, session, q, retryDelay_, [&](ItemPage& page) {
        for (auto& m : page.items) {
            m.accountId = accountId;
            artists.push_back(std::move(m));
        }
    });
    q.types = {ItemType::MusicAlbum};
    forEachPage(connector, session, q, retryDelay_, [&](ItemPage& page) {
        for (auto& m : page.items) {
            m.accountId = accountId;
            albums.push_back(std::move(m));
        }
    });
    q.types = {ItemType::Audio};
    forEachPage(connector, session, q, retryDelay_, [&](ItemPage& page) {
        for (auto& m : page.items) {
            m.accountId = accountId;
            songs.push_back(std::move(m));
        }
        if (progress) progress(static_cast<int>(songs.size()), page.total);
    });

    std::map<std::string, int> albumCount;
    for (const auto& a : albums)
        if (!a.albumArtists.empty()) albumCount[a.albumArtists.front().id]++;

    const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                         std::chrono::system_clock::now().time_since_epoch()).count();
    db_.transaction([&] {
        for (const char* table : {"music_artists", "music_albums", "music_songs"})
            db_.run(std::string("DELETE FROM ") + table + " WHERE account_id = ? AND library_id = ?",
                    {accountId, libraryId});
        for (const auto& a : artists) {
            db_.run("INSERT OR REPLACE INTO music_artists (account_id, id, library_id, name, sort_name, album_count, "
                    "favorite, json) VALUES (?, ?, ?, ?, ?, ?, ?, ?)",
                    {accountId, a.id, libraryId, a.name, sortName(a), albumCount[a.id], a.userData.favorite ? 1 : 0,
                     toJson(a).dump()});
        }
        for (const auto& a : albums) {
            const std::string artistId = a.albumArtists.empty() ? std::string() : a.albumArtists.front().id;
            db_.run("INSERT OR REPLACE INTO music_albums (account_id, id, library_id, name, sort_name, artist, "
                    "artist_id, year, date_created, favorite, json) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
                    {accountId, a.id, libraryId, a.name, sortName(a), a.albumArtist, artistId, a.year,
                     a.dateCreated, a.userData.favorite ? 1 : 0, toJson(a).dump()});
        }
        for (const auto& s : songs) {
            std::string artistIds = "|";
            std::string artist;
            for (const auto& r : s.artists) {
                artistIds += r.id + "|";
                if (!artist.empty()) artist += ", ";
                artist += r.name;
            }
            for (const auto& r : s.albumArtists)
                if (artistIds.find("|" + r.id + "|") == std::string::npos) artistIds += r.id + "|";
            if (artist.empty()) artist = s.albumArtist;
            db_.run("INSERT OR REPLACE INTO music_songs (account_id, id, library_id, name, sort_name, album_id, "
                    "album, artist, artist_ids, disc, track, runtime_ms, date_created, favorite, play_count, json) "
                    "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
                    {accountId, s.id, libraryId, s.name, sortName(s), s.albumId, s.album, artist, artistIds,
                     std::max(s.parentIndex, 0), std::max(s.index, 0), static_cast<int64_t>(s.runtimeMs),
                     s.dateCreated, s.userData.favorite ? 1 : 0, s.userData.playCount, songJson(s).dump()});
        }
        db_.run("INSERT OR REPLACE INTO music_sync (account_id, library_id, synced_at, artists, albums, songs) "
                "VALUES (?, ?, ?, ?, ?, ?)",
                {accountId, libraryId, static_cast<int64_t>(now), static_cast<int64_t>(artists.size()),
                 static_cast<int64_t>(albums.size()), static_cast<int64_t>(songs.size())});
    });
    return Counts{static_cast<int>(artists.size()), static_cast<int>(albums.size()), static_cast<int>(songs.size())};
}

Json MusicLibrary::status(const std::string& accountId) {
    Json libs = Json::array();
    long long artists = 0, albums = 0, songs = 0;
    for (const auto& r : db_.query("SELECT library_id, synced_at, artists, albums, songs FROM music_sync WHERE "
                                   "account_id = ? ORDER BY library_id",
                                   {accountId})) {
        libs.push_back(Json{{"libraryId", text(r, 0)},
                            {"syncedAt", integer(r, 1)},
                            {"artists", integer(r, 2)},
                            {"albums", integer(r, 3)},
                            {"songs", integer(r, 4)}});
        artists += integer(r, 2);
        albums += integer(r, 3);
        songs += integer(r, 4);
    }
    return Json{{"libraries", libs}, {"artists", artists}, {"albums", albums}, {"songs", songs}};
}

bool MusicLibrary::hasSongs(const std::string& accountId) {
    return !db_.query("SELECT 1 FROM music_songs WHERE account_id = ? LIMIT 1", {accountId}).empty();
}

Json MusicLibrary::artists(const std::string& accountId, const Json& p) {
    std::string where = "account_id = ?";
    std::vector<Database::Param> params{accountId};
    if (const std::string s = params::optString(p, "search"); !s.empty()) {
        where += " AND name LIKE ? ESCAPE '\\'";
        params.emplace_back(likeAnywhere(s));
    }
    if (params::optBool(p, "favorite", false)) where += " AND favorite = 1";
    const std::string dir = params::optBool(p, "descending", false) ? " DESC" : "";
    return pageOf(db_, "music_artists", where, params, "sort_name COLLATE NOCASE" + dir + ", id", p);
}

Json MusicLibrary::albums(const std::string& accountId, const Json& p) {
    std::string where = "account_id = ?";
    std::vector<Database::Param> params{accountId};
    if (const std::string s = params::optString(p, "search"); !s.empty()) {
        where += " AND (name LIKE ? ESCAPE '\\' OR artist LIKE ? ESCAPE '\\')";
        params.emplace_back(likeAnywhere(s));
        params.emplace_back(likeAnywhere(s));
    }
    if (const std::string a = params::optString(p, "artistId"); !a.empty()) {
        where += " AND artist_id = ?";
        params.emplace_back(a);
    }
    if (params::optBool(p, "favorite", false)) where += " AND favorite = 1";
    const std::string sort = params::optString(p, "sortBy", "name");
    const std::string dir = params::optBool(p, "descending", false) ? " DESC" : "";
    std::string order = "sort_name COLLATE NOCASE" + dir;
    if (sort == "artist") order = "artist COLLATE NOCASE" + dir + ", year, sort_name COLLATE NOCASE";
    else if (sort == "year") order = "year" + dir + ", sort_name COLLATE NOCASE";
    else if (sort == "dateAdded") order = "date_created" + dir + ", sort_name COLLATE NOCASE";
    else if (sort == "random") order = "RANDOM()";
    else if (sort != "name") throw Error(ErrorCode::InvalidArgument, "Unknown sort: " + sort);
    return pageOf(db_, "music_albums", where, params, order + ", id", p);
}

Json MusicLibrary::songs(const std::string& accountId, const Json& p) {
    std::string where = "account_id = ?";
    std::vector<Database::Param> params{accountId};
    if (const std::string s = params::optString(p, "search"); !s.empty()) {
        where += " AND (name LIKE ? ESCAPE '\\' OR album LIKE ? ESCAPE '\\' OR artist LIKE ? ESCAPE '\\')";
        for (int i = 0; i < 3; i++) params.emplace_back(likeAnywhere(s));
    }
    if (const std::string a = params::optString(p, "albumId"); !a.empty()) {
        where += " AND album_id = ?";
        params.emplace_back(a);
    }
    if (const std::string a = params::optString(p, "artistId"); !a.empty()) {
        where += " AND artist_ids LIKE ?";
        params.emplace_back("%|" + a + "|%");
    }
    if (params::optBool(p, "favorite", false)) where += " AND favorite = 1";
    const std::string sort = params::optString(p, "sortBy", "name");
    const std::string dir = params::optBool(p, "descending", false) ? " DESC" : "";
    std::string order = "sort_name COLLATE NOCASE" + dir;
    if (sort == "album") order = "album COLLATE NOCASE" + dir + ", disc, track";
    else if (sort == "artist") order = "artist COLLATE NOCASE" + dir + ", album COLLATE NOCASE, disc, track";
    else if (sort == "dateAdded") order = "date_created" + dir + ", album COLLATE NOCASE, disc, track";
    else if (sort == "playCount") order = "play_count" + dir + ", sort_name COLLATE NOCASE";
    else if (sort == "random") order = "RANDOM()";
    else if (sort != "name") throw Error(ErrorCode::InvalidArgument, "Unknown sort: " + sort);
    return pageOf(db_, "music_songs", where, params, order + ", id", p);
}

Json MusicLibrary::album(const std::string& accountId, const std::string& id) {
    const auto rows = db_.query("SELECT json FROM music_albums WHERE account_id = ? AND id = ?", {accountId, id});
    if (rows.empty()) throw Error(ErrorCode::NotFound, "That album isn't in the music library");
    return Json{{"album", parsed(text(rows[0], 0))},
                {"songs", listOf(db_, "SELECT json FROM music_songs WHERE account_id = ? AND album_id = ? ORDER BY "
                                      "disc, track, sort_name COLLATE NOCASE",
                                 {accountId, id})}};
}

Json MusicLibrary::artist(const std::string& accountId, const std::string& id) {
    const auto rows = db_.query("SELECT json FROM music_artists WHERE account_id = ? AND id = ?", {accountId, id});
    if (rows.empty()) throw Error(ErrorCode::NotFound, "That artist isn't in the music library");
    const std::string like = "%|" + id + "|%";
    return Json{
        {"artist", parsed(text(rows[0], 0))},
        {"albums", listOf(db_, "SELECT json FROM music_albums WHERE account_id = ? AND artist_id = ? ORDER BY year "
                               "DESC, sort_name COLLATE NOCASE",
                          {accountId, id})},
        // Albums by others the artist sings on.
        {"appearsOn", listOf(db_, "SELECT json FROM music_albums WHERE account_id = ? AND artist_id != ? AND id IN "
                                  "(SELECT album_id FROM music_songs WHERE account_id = ? AND artist_ids LIKE ?) "
                                  "ORDER BY year DESC, sort_name COLLATE NOCASE",
                             {accountId, id, accountId, like})},
        {"topSongs", listOf(db_, "SELECT json FROM music_songs WHERE account_id = ? AND artist_ids LIKE ? AND "
                                 "play_count > 0 ORDER BY play_count DESC, sort_name COLLATE NOCASE LIMIT 10",
                            {accountId, like})},
    };
}

Json MusicLibrary::search(const std::string& accountId, const std::string& query, int limit) {
    const Json p{{"search", query}, {"limit", limit}};
    return Json{{"artists", artists(accountId, p)["items"]},
                {"albums", albums(accountId, p)["items"]},
                {"songs", songs(accountId, p)["items"]}};
}

std::vector<Json> MusicLibrary::songsOf(const std::string& accountId, const std::string& albumId,
                                        const std::string& artistId, const std::vector<std::string>& ids) {
    std::vector<Json> out;
    if (!albumId.empty()) {
        Json a = album(accountId, albumId);
        for (auto& j : a["songs"]) out.push_back(std::move(j));
    } else if (!artistId.empty()) {
        for (const auto& r : db_.query("SELECT s.json FROM music_songs s LEFT JOIN music_albums a ON a.account_id "
                                       "= s.account_id AND a.id = s.album_id WHERE s.account_id = ? AND "
                                       "s.artist_ids LIKE ? ORDER BY a.year, a.sort_name COLLATE NOCASE, "
                                       "s.album_id, s.disc, s.track",
                                       {accountId, "%|" + artistId + "|%"}))
            out.push_back(parsed(text(r, 0)));
    } else {
        for (const auto& id : ids) {
            const auto rows = db_.query("SELECT json FROM music_songs WHERE account_id = ? AND id = ?", {accountId, id});
            if (!rows.empty()) out.push_back(parsed(text(rows[0], 0)));
        }
    }
    return out;
}

} // namespace finstack
