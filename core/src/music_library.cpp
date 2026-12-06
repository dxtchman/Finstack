// The music libraries copied into the database. A sync reads a whole library from the server (albums, album
// artists, songs, 200 at a time) and replaces the copy in one transaction, so a failed sync leaves the old copy.
#include <algorithm>
#include <chrono>
#include <cctype>
#include <climits>
#include <ctime>
#include <future>
#include <map>
#include <set>
#include <thread>

#include "finstack/error.hpp"
#include "finstack/log.hpp"
#include "finstack/media.hpp"
#include "finstack/music.hpp"
#include "mixes.hpp"
#include "genre_families.hpp"
#include "taste_picker.hpp"
#include "params.hpp"

namespace finstack {

namespace {

// Small enough pages that a slow server (thousands of songs on a NAS) answers each in time.
constexpr int kPage = 200;
constexpr int kIdsPage = 1000;  // pages of bare ids, for checking the copy against the server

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

/** Text for a LIKE pattern with its %, _ and \ taken literally (ESCAPE '\'). */
std::string escapeLike(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '%' || c == '_' || c == '\\') out += '\\';
        out += c;
    }
    return out;
}

/** A LIKE pattern matching text anywhere, with the user's %, _ and \ taken literally. */
std::string likeAnywhere(const std::string& s) { return "%" + escapeLike(s) + "%"; }

std::string sortName(const MediaItem& m) { return m.sortName.empty() ? m.name : m.sortName; }

// A name's place in the name order, for songs, albums and artists. Not the server's sort name: Jellyfin's for a song
// starts with its disc and track ("0001 - 0005 - I"), and for albums it drops a leading "A" ("A Beautiful Lie" under
// B). Lowercase, no accents or punctuation, a leading "the" ignored, numbers in number order ("2" before "10").
std::string titleSortKey(const std::string& name) {
    std::string folded = taste_picker::foldAccents(name), out;
    bool space = false;
    for (size_t i = 0; i < folded.size();) {
        const unsigned char c = static_cast<unsigned char>(folded[i]);
        if (std::isdigit(c)) {
            size_t j = i;
            while (j < folded.size() && std::isdigit(static_cast<unsigned char>(folded[j]))) j++;
            if (space && !out.empty()) out += ' ';
            const std::string digits = folded.substr(i, j - i);
            if (digits.size() < 10) out += std::string(10 - digits.size(), '0');
            out += digits;
            space = false;
            i = j;
        } else if (std::isalpha(c)) {
            if (space && !out.empty()) out += ' ';
            out += static_cast<char>(std::tolower(c));
            space = false;
            i++;
        } else {
            space = true;
            i++;
        }
    }
    if (out.rfind("the ", 0) == 0 && out.size() > 4) out = out.substr(4);
    return out.empty() ? name : out;
}

/** One page, asked again once when the server didn't answer in time or stumbled (a busy server often does). */
// A page with no answer (a phone changing networks, a server busy for a moment) is asked for again after a
// pause, five more times with pauses twice as long each time (about 45 seconds in all), before the copy gives up.
ItemPage pageWithRetry(Connector& c, const Session& s, const ItemQuery& q, std::chrono::milliseconds delay) {
    constexpr int kAttempts = 6;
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
    q.limit = q.idsOnly ? kIdsPage : kPage;
    q.lean = true;
    const int size = q.limit;
    // The first page says how many there are; the rest are asked for kParallelPages at a time, handed on in order.
    // Servers that don't say (Subsonic: total -1) are asked until a page comes back short.
    ItemPage first = pageWithRetry(c, s, q, delay);
    const bool known = first.total >= 0;
    const int total = known ? first.total : INT_MAX;
    int next = static_cast<int>(first.items.size());
    const bool more = !first.items.empty() && next < total && (known || next >= size);
    fn(first);
    if (!more) return;
    while (next < total) {
        std::vector<std::future<ItemPage>> batch;
        for (int i = 0; i < kParallelPages && next < total; i++, next += size) {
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
                if (static_cast<int>(page.items.size()) < size) shortPage = true;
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
    // The rows before the page are stepped over in the index alone (the letter scrubber asks for pages 30,000
    // rows in); only the page's own rows are read whole.
    const auto rows = db.query("SELECT json FROM " + from + " WHERE rowid IN (SELECT rowid FROM " + from + " WHERE " +
                                   where + " ORDER BY " + order + " LIMIT ? OFFSET ?) ORDER BY " + order,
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

namespace {

// "|Rock|Indie|": genres stored so one can be matched with LIKE '%|Rock|%'.
std::string genreList(const std::vector<std::string>& genres) {
    if (genres.empty()) return {};
    std::string out = "|";
    for (const auto& g : genres) out += g + "|";
    return out;
}

long long nowSeconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}

// "2026-12-04T22:10:00Z" for a time in seconds since 1970, as the servers take it.
std::string isoUtc(long long seconds) {
    const std::time_t t = static_cast<std::time_t>(seconds);
    std::tm tm{};
#if defined(_WIN32)
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buf;
}

// A copy older than this is redone whole: it's also how deletions the counts can't see get caught.
constexpr long long kChangesFor = 7 * 24 * 3600;
// Asked for from a little before the last copy, for clocks that don't quite agree.
constexpr long long kOverlap = 15 * 60;

} // namespace

void MusicLibrary::storeArtist(const std::string& accountId, const std::string& libraryId, const MediaItem& a,
                               int albums) {
    db_.run("INSERT OR REPLACE INTO music_artists (account_id, id, library_id, name, sort_name, album_count, "
            "favorite, json) VALUES (?, ?, ?, ?, ?, ?, ?, ?)",
            {accountId, a.id, libraryId, a.name, titleSortKey(a.name), albums, a.userData.favorite ? 1 : 0,
             toJson(a).dump()});
}

void MusicLibrary::storeAlbum(const std::string& accountId, const std::string& libraryId, const MediaItem& a) {
    const std::string artistId = a.albumArtists.empty() ? std::string() : a.albumArtists.front().id;
    db_.run("INSERT OR REPLACE INTO music_albums (account_id, id, library_id, name, sort_name, artist, "
            "artist_id, year, date_created, favorite, json, genres) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
            {accountId, a.id, libraryId, a.name, titleSortKey(a.name), a.albumArtist, artistId, a.year, a.dateCreated,
             a.userData.favorite ? 1 : 0, toJson(a).dump(), genreList(a.genres)});
}

void MusicLibrary::storeSong(const std::string& accountId, const std::string& libraryId, const MediaItem& s) {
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
            "album, artist, artist_ids, disc, track, runtime_ms, date_created, favorite, play_count, json, genres, "
            "date_played) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
            {accountId, s.id, libraryId, s.name, titleSortKey(s.name), s.albumId, s.album, artist, artistIds,
             std::max(s.parentIndex, 0), std::max(s.index, 0), static_cast<int64_t>(s.runtimeMs), s.dateCreated,
             s.userData.favorite ? 1 : 0, s.userData.playCount, songJson(s).dump(), genreList(s.genres),
             s.userData.lastPlayed});
}

void MusicLibrary::countAlbums(const std::string& accountId, const std::string& libraryId) {
    db_.run("UPDATE music_artists SET album_count = (SELECT COUNT(*) FROM music_albums b WHERE "
            "b.account_id = music_artists.account_id AND b.artist_id = music_artists.id) "
            "WHERE account_id = ? AND library_id = ?",
            {accountId, libraryId});
}

void MusicLibrary::markSynced(const std::string& accountId, const std::string& libraryId) {
    const auto count = [&](const char* table) {
        const auto r = db_.query(std::string("SELECT COUNT(*) FROM ") + table +
                                     " WHERE account_id = ? AND library_id = ?",
                                 {accountId, libraryId});
        return r.empty() ? int64_t{0} : static_cast<int64_t>(integer(r[0], 0));
    };
    db_.run("INSERT OR REPLACE INTO music_sync (account_id, library_id, synced_at, artists, albums, songs) "
            "VALUES (?, ?, ?, ?, ?, ?)",
            {accountId, libraryId, static_cast<int64_t>(nowSeconds()), count("music_artists"),
             count("music_albums"), count("music_songs")});
}

// Brings the copy up to date from what changed since `since`. When the counts then don't match the server's
// (something was deleted, or added while the last copy was being made), the ids are compared: what's gone is
// removed and what's missing is asked for by id. Much less than copying everything again.
void MusicLibrary::syncChanges(Connector& connector, const Session& session, const std::string& accountId,
                               const std::string& libraryId, long long since,
                               const std::function<void(int, int)>& progress) {
    const std::string from = isoUtc(since - kOverlap);
    ItemQuery base;
    base.parentId = libraryId;
    base.recursive = true;
    base.sortBy = SortBy::DateAdded;

    // The artists are few: always copied whole (the album artists list can't be asked for changes).
    std::vector<MediaItem> artists;
    base.types = {ItemType::MusicArtist};
    forEachPage(connector, session, base, retryDelay_, [&](ItemPage& page) {
        for (auto& m : page.items) artists.push_back(std::move(m));
    });

    struct Kind {
        ItemType type;
        const char* table;
        std::map<std::string, MediaItem> fetched;  // by id
        std::vector<std::string> gone;
        int total = 0;
    };
    Kind kinds[] = {{ItemType::MusicAlbum, "music_albums", {}, {}, 0}, {ItemType::Audio, "music_songs", {}, {}, 0}};
    const auto localIds = [&](const char* table) {
        std::set<std::string> out;
        for (const auto& r : db_.query(std::string("SELECT id FROM ") + table + " WHERE account_id = ? AND library_id = ?",
                                       {accountId, libraryId}))
            out.insert(text(r, 0));
        return out;
    };

    for (Kind& k : kinds) {
        // New and changed on the server, then the ones whose favourite or play count changed.
        for (int pass = 0; pass < 2; pass++) {
            ItemQuery q = base;
            q.types = {k.type};
            (pass == 0 ? q.changedSince : q.userChangedSince) = from;
            forEachPage(connector, session, q, retryDelay_, [&](ItemPage& page) {
                for (auto& m : page.items) k.fetched[m.id] = std::move(m);
            });
        }
        ItemQuery count = base;
        count.types = {k.type};
        count.idsOnly = true;
        count.limit = 1;
        k.total = pageWithRetry(connector, session, count, retryDelay_).total;

        std::set<std::string> local = localIds(k.table);
        size_t after = local.size();
        for (const auto& [id, m] : k.fetched)
            if (!local.count(id)) after++;
        if (static_cast<int>(after) == k.total) continue;

        // The counts differ: compare ids.
        std::set<std::string> server;
        ItemQuery ids = base;
        ids.types = {k.type};
        ids.idsOnly = true;
        forEachPage(connector, session, ids, retryDelay_, [&](ItemPage& page) {
            for (const auto& m : page.items) server.insert(m.id);
        });
        k.total = static_cast<int>(server.size());
        for (const auto& id : local)
            if (!server.count(id)) k.gone.push_back(id);
        std::vector<std::string> missing;
        for (const auto& id : server)
            if (!local.count(id) && !k.fetched.count(id)) missing.push_back(id);
        log::info("music", std::string(k.table) + ": " + std::to_string(k.gone.size()) + " gone, " +
                               std::to_string(missing.size()) + " missing");
        for (size_t at = 0; at < missing.size(); at += kPage) {
            ItemQuery q = base;
            q.types = {k.type};
            q.lean = true;
            q.limit = kPage;
            q.ids.assign(missing.begin() + at, missing.begin() + std::min(missing.size(), at + kPage));
            for (auto& m : pageWithRetry(connector, session, q, retryDelay_).items) k.fetched[m.id] = std::move(m);
        }
    }

    db_.transaction([&] {
        for (Kind& k : kinds) {
            for (auto& [id, m] : k.fetched) {
                m.accountId = accountId;
                if (k.type == ItemType::MusicAlbum) storeAlbum(accountId, libraryId, m);
                else storeSong(accountId, libraryId, m);
            }
            for (const auto& id : k.gone)
                db_.run(std::string("DELETE FROM ") + k.table + " WHERE account_id = ? AND id = ?", {accountId, id});
        }
        db_.run("DELETE FROM music_artists WHERE account_id = ? AND library_id = ?", {accountId, libraryId});
        for (auto& a : artists) {
            a.accountId = accountId;
            storeArtist(accountId, libraryId, a, 0);
        }
        countAlbums(accountId, libraryId);
        markSynced(accountId, libraryId);
    });
    if (progress) progress(kinds[1].total, kinds[1].total);
}

MusicLibrary::Counts MusicLibrary::sync(Connector& connector, const Session& session, const std::string& accountId,
                                        const std::string& libraryId,
                                        const std::function<void(int, int)>& progress, bool full) {
    if (!connector.canListChanges()) full = true;
    if (!full) {
        const auto last = db_.query("SELECT synced_at FROM music_sync WHERE account_id = ? AND library_id = ?",
                                    {accountId, libraryId});
        const long long since = last.empty() ? 0 : integer(last[0], 0);
        if (since > 0 && nowSeconds() - since < kChangesFor) {
            syncChanges(connector, session, accountId, libraryId, since, progress);
            classifyFamilies(accountId);
            const auto r = db_.query("SELECT artists, albums, songs FROM music_sync WHERE account_id = ? AND "
                                     "library_id = ?",
                                     {accountId, libraryId});
            return Counts{static_cast<int>(integer(r[0], 0)), static_cast<int>(integer(r[0], 1)),
                          static_cast<int>(integer(r[0], 2))};
        }
    }

    std::vector<MediaItem> artists, albums, songs;
    ItemQuery q;
    q.parentId = libraryId;
    q.recursive = true;
    // Oldest first: songs added while the copy runs land at the end instead of shifting the pages.
    q.sortBy = SortBy::DateAdded;

    q.types = {ItemType::MusicArtist};
    forEachPage(connector, session, q, retryDelay_, [&](ItemPage& page) {
        for (auto& m : page.items) artists.push_back(std::move(m));
    });
    q.types = {ItemType::MusicAlbum};
    forEachPage(connector, session, q, retryDelay_, [&](ItemPage& page) {
        for (auto& m : page.items) albums.push_back(std::move(m));
    });
    q.types = {ItemType::Audio};
    forEachPage(connector, session, q, retryDelay_, [&](ItemPage& page) {
        for (auto& m : page.items) songs.push_back(std::move(m));
        if (progress) progress(static_cast<int>(songs.size()), page.total);
    });

    db_.transaction([&] {
        for (const char* table : {"music_artists", "music_albums", "music_songs"})
            db_.run(std::string("DELETE FROM ") + table + " WHERE account_id = ? AND library_id = ?",
                    {accountId, libraryId});
        for (auto& a : artists) {
            a.accountId = accountId;
            storeArtist(accountId, libraryId, a, 0);
        }
        for (auto& a : albums) {
            a.accountId = accountId;
            storeAlbum(accountId, libraryId, a);
        }
        for (auto& s : songs) {
            s.accountId = accountId;
            storeSong(accountId, libraryId, s);
        }
        countAlbums(accountId, libraryId);
        markSynced(accountId, libraryId);
    });
    classifyFamilies(accountId);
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
    if (const std::string g = params::optString(p, "genre"); !g.empty()) {
        where += " AND genres LIKE ? ESCAPE '\\'";
        params.emplace_back("%|" + escapeLike(g) + "|%");
    }
    if (const std::string f = params::optString(p, "family"); !f.empty()) {
        where += " AND family = ?";
        params.emplace_back(f);
    }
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
    if (const std::string g = params::optString(p, "genre"); !g.empty()) {
        where += " AND genres LIKE ? ESCAPE '\\'";
        params.emplace_back("%|" + escapeLike(g) + "|%");
    }
    if (const std::string f = params::optString(p, "family"); !f.empty()) {
        where += " AND family = ?";
        params.emplace_back(f);
    }
    std::string sort = params::optString(p, "sortBy", "name");
    bool descending = params::optBool(p, "descending", false);
    // The smart lists: a filter and an order of their own.
    if (const std::string list = params::optString(p, "list"); !list.empty()) {
        if (list == "favorites") where += " AND favorite = 1";
        else if (list == "recentlyAdded") sort = "dateAdded", descending = true;
        else if (list == "recentlyPlayed") where += " AND date_played != ''", sort = "datePlayed", descending = true;
        else if (list == "mostPlayed") where += " AND play_count > 0", sort = "playCount", descending = true;
        else throw Error(ErrorCode::InvalidArgument, "Unknown list: " + list);
    }
    const std::string dir = descending ? " DESC" : "";
    std::string order = "sort_name COLLATE NOCASE" + dir;
    if (sort == "album") order = "album COLLATE NOCASE" + dir + ", disc, track";
    else if (sort == "datePlayed") order = "date_played" + dir + ", sort_name COLLATE NOCASE";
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

// ---------------------------------------------------------------- playlists

namespace {

void storePlaylistSongs(Database& db, const std::string& accountId, const std::string& playlistId,
                        const std::vector<MediaItem>& items) {
    db.run("DELETE FROM music_playlist_songs WHERE account_id = ? AND playlist_id = ?", {accountId, playlistId});
    int position = 0;
    int64_t runtime = 0;
    for (const auto& m : items) {
        if (m.type != ItemType::Audio) continue;
        MediaItem song = m;
        song.accountId = accountId;
        db.run("INSERT INTO music_playlist_songs (account_id, playlist_id, position, song_id, entry_id, json) "
               "VALUES (?, ?, ?, ?, ?, ?)",
               {accountId, playlistId, position++, song.id, song.playlistItemId, songJson(song).dump()});
        runtime += song.runtimeMs;
    }
    db.run("UPDATE music_playlists SET song_count = ?, runtime_ms = ? WHERE account_id = ? AND id = ?",
           {static_cast<int64_t>(position), runtime, accountId, playlistId});
}

void storePlaylist(Database& db, const std::string& accountId, MediaItem p) {
    p.accountId = accountId;
    db.run("INSERT OR REPLACE INTO music_playlists (account_id, id, name, sort_name, song_count, runtime_ms, json) "
           "VALUES (?, ?, ?, ?, ?, ?, ?)",
           {accountId, p.id, p.name, sortName(p), static_cast<int64_t>(std::max(p.childCount, 0)),
            static_cast<int64_t>(p.runtimeMs), toJson(p).dump()});
}

} // namespace

void MusicLibrary::syncPlaylists(Connector& connector, const Session& session, const std::string& accountId) {
    std::vector<MediaItem> lists = connector.playlists(session, true);
    // What's in each, four playlists at a time.
    std::vector<std::vector<MediaItem>> contents(lists.size());
    for (size_t at = 0; at < lists.size(); at += kParallelPages) {
        std::vector<std::future<std::vector<MediaItem>>> batch;
        for (size_t i = at; i < lists.size() && i < at + kParallelPages; i++)
            batch.push_back(std::async(std::launch::async, [&, i] {
                return connector.playlistItems(session, lists[i].id);
            }));
        for (size_t i = 0; i < batch.size(); i++) contents[at + i] = batch[i].get();
    }
    db_.transaction([&] {
        db_.run("DELETE FROM music_playlists WHERE account_id = ?", {accountId});
        db_.run("DELETE FROM music_playlist_songs WHERE account_id = ?", {accountId});
        for (size_t i = 0; i < lists.size(); i++) {
            // A playlist of only videos isn't a music playlist (an empty one might become one).
            const bool songs = std::any_of(contents[i].begin(), contents[i].end(),
                                           [](const MediaItem& m) { return m.type == ItemType::Audio; });
            if (!contents[i].empty() && !songs) continue;
            storePlaylist(db_, accountId, lists[i]);
            storePlaylistSongs(db_, accountId, lists[i].id, contents[i]);
        }
    });
}

void MusicLibrary::syncPlaylist(Connector& connector, const Session& session, const std::string& accountId,
                                const std::string& playlistId) {
    MediaItem p;
    for (auto& l : connector.playlists(session, true))
        if (l.id == playlistId) p = std::move(l);
    if (p.id.empty()) {
        forgetPlaylist(accountId, playlistId);
        return;
    }
    std::vector<MediaItem> items = connector.playlistItems(session, playlistId);
    db_.transaction([&] {
        storePlaylist(db_, accountId, p);
        storePlaylistSongs(db_, accountId, playlistId, items);
    });
}

void MusicLibrary::forgetPlaylist(const std::string& accountId, const std::string& playlistId) {
    db_.transaction([&] {
        db_.run("DELETE FROM music_playlists WHERE account_id = ? AND id = ?", {accountId, playlistId});
        db_.run("DELETE FROM music_playlist_songs WHERE account_id = ? AND playlist_id = ?", {accountId, playlistId});
    });
}

Json MusicLibrary::playlists(const std::string& accountId, const Json& p) {
    std::string where = "account_id = ?";
    std::vector<Database::Param> params{accountId};
    if (const std::string s = params::optString(p, "search"); !s.empty()) {
        where += " AND name LIKE ? ESCAPE '\\'";
        params.emplace_back(likeAnywhere(s));
    }
    Json page = pageOf(db_, "music_playlists", where, params, "sort_name COLLATE NOCASE, id", p);
    // The counts kept beside the json are the ones that are up to date.
    const auto counts = db_.query("SELECT id, song_count, runtime_ms FROM music_playlists WHERE account_id = ?",
                                  {accountId});
    std::map<std::string, std::pair<int64_t, int64_t>> byId;
    for (const auto& r : counts) byId[text(r, 0)] = {integer(r, 1), integer(r, 2)};
    for (auto& item : page["items"]) {
        const auto it = byId.find(item.value("id", std::string()));
        if (it == byId.end()) continue;
        item["childCount"] = it->second.first;
        item["runtimeMs"] = it->second.second;
    }
    return page;
}

Json MusicLibrary::playlist(const std::string& accountId, const std::string& id) {
    const auto rows = db_.query("SELECT json, song_count, runtime_ms FROM music_playlists WHERE account_id = ? AND id = ?",
                                {accountId, id});
    if (rows.empty()) throw Error(ErrorCode::NotFound, "That playlist isn't in the music library");
    Json list = parsed(text(rows[0], 0));
    list["childCount"] = integer(rows[0], 1);
    list["runtimeMs"] = integer(rows[0], 2);
    // The library's copy of each song when there is one (favourites and plays kept up to date there).
    Json songs = Json::array();
    for (const auto& r : db_.query("SELECT p.json, s.json, p.entry_id FROM music_playlist_songs p LEFT JOIN "
                                   "music_songs s ON s.account_id = p.account_id AND s.id = p.song_id WHERE "
                                   "p.account_id = ? AND p.playlist_id = ? ORDER BY p.position",
                                   {accountId, id})) {
        Json song = text(r, 1).empty() ? parsed(text(r, 0)) : parsed(text(r, 1));
        song["playlistItemId"] = text(r, 2);
        songs.push_back(std::move(song));
    }
    return Json{{"playlist", list}, {"songs", songs}};
}

// ---------------------------------------------------------------- genres and letters

Json MusicLibrary::genres(const std::string& accountId, const Json& p) {
    // The tags as they are, when asked for.
    if (params::optBool(p, "tags", false)) {
        struct Count {
            int songs = 0;
            std::set<std::string> albums;
        };
        std::map<std::string, Count> byName;
        for (const auto& r : db_.query("SELECT genres, album_id FROM music_songs WHERE account_id = ? AND genres != ''",
                                       {accountId})) {
            for (const auto& g : genres::splitTags(text(r, 0))) {
                Count& c = byName[g];
                c.songs++;
                c.albums.insert(text(r, 1));
            }
        }
        std::vector<std::pair<std::string, Count*>> sorted;
        for (auto& [name, c] : byName) sorted.emplace_back(name, &c);
        const bool byNameOrder = params::optString(p, "sortBy", "songs") == "name";
        std::stable_sort(sorted.begin(), sorted.end(), [&](const auto& a, const auto& b) {
            return byNameOrder ? false : a.second->songs > b.second->songs;
        });
        Json out = Json::array();
        for (const auto& [name, c] : sorted)
            out.push_back(Json{{"name", name}, {"songs", c->songs}, {"albums", static_cast<int>(c->albums.size())}});
        return Json{{"genres", out}};
    }
    // The familiar genres every song is filed under (one each), biggest first, with their colours.
    std::map<std::string, std::pair<int, int>> counts;  // family: songs, albums
    for (const auto& r : db_.query("SELECT family, COUNT(*) FROM music_songs WHERE account_id = ? AND family != '' "
                                   "GROUP BY family",
                                   {accountId}))
        counts[text(r, 0)].first = static_cast<int>(integer(r, 1));
    for (const auto& r : db_.query("SELECT family, COUNT(*) FROM music_albums WHERE account_id = ? AND family != '' "
                                   "GROUP BY family",
                                   {accountId}))
        counts[text(r, 0)].second = static_cast<int>(integer(r, 1));
    std::vector<const genres::Family*> list;
    for (const auto& f : genres::all())
        if (counts[f.id].first > 0) list.push_back(&f);
    const bool byNameOrder = params::optString(p, "sortBy", "songs") == "name";
    std::stable_sort(list.begin(), list.end(), [&](const genres::Family* a, const genres::Family* b) {
        return byNameOrder ? a->name < b->name : counts[a->id].first > counts[b->id].first;
    });
    Json out = Json::array();
    for (const auto* f : list)
        out.push_back(Json{{"id", f->id}, {"name", f->name}, {"songs", counts[f->id].first},
                           {"albums", counts[f->id].second}, {"c1", genres::colour(f->c1)}, {"c2", genres::colour(f->c2)}});
    const auto other = db_.query("SELECT COUNT(*) FROM music_songs WHERE account_id = ? AND family = ''", {accountId});
    return Json{{"genres", out}, {"unsorted", other.empty() ? 0 : integer(other[0], 0)}};
}

void MusicLibrary::classifyFamilies(const std::string& accountId) {
    const auto started = std::chrono::steady_clock::now();
    std::vector<genres::SongTags> songs;
    std::vector<std::string> albumOf;
    std::vector<std::string> sortKeys;
    for (const auto& r : db_.query("SELECT id, artist, genres, album_id, name FROM music_songs WHERE account_id = ?", {accountId})) {
        const std::string artists = text(r, 1);
        songs.push_back(genres::SongTags{text(r, 0), artists.substr(0, artists.find(", ")), text(r, 2)});
        albumOf.push_back(text(r, 3));
        sortKeys.push_back(titleSortKey(text(r, 4)));
    }
    // What each artist plays, from MusicBrainz, keyed as classify() looks it up (the artist name lowercased).
    genres::Priors priors;
    {
        const auto byKey = artistPriors();
        if (!byKey.empty())
            for (const auto& s : songs) {
                std::string lowered = s.artist;
                for (char& c : lowered) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (priors.count(lowered)) continue;
                if (auto it = byKey.find(taste_picker::normName(s.artist)); it != byKey.end()) priors[lowered] = it->second;
            }
    }
    const auto ranked = genres::classify(songs, priors);
    std::map<std::string, std::map<std::string, int>> albumFamilies;
    db_.transaction([&] {
        for (size_t i = 0; i < songs.size(); i++) {
            auto it = ranked.find(songs[i].key);
            const auto fams = it == ranked.end() ? std::vector<std::string>{} : genres::familiesOf(it->second);
            std::string joined;
            for (const auto& f : fams) joined += (joined.empty() ? "" : "|") + f;
            const std::string primary = fams.empty() ? "" : fams.front();
            if (!primary.empty()) albumFamilies[albumOf[i]][primary]++;
            // The name order too (copies from before kept the server's track-number sort names).
            db_.run("UPDATE music_songs SET family = ?, families = ?, sort_name = ? WHERE account_id = ? AND id = ?",
                    {primary, joined, sortKeys[i], accountId, songs[i].key});
        }
        db_.run("UPDATE music_albums SET family = '' WHERE account_id = ?", {accountId});
        // Albums' and artists' name order too (copies from before kept the server's sort names).
        for (const char* table : {"music_albums", "music_artists"})
            for (const auto& r : db_.query(std::string("SELECT id, name, sort_name FROM ") + table + " WHERE account_id = ?", {accountId}))
                if (const std::string key = titleSortKey(text(r, 1)); key != text(r, 2))
                    db_.run(std::string("UPDATE ") + table + " SET sort_name = ? WHERE account_id = ? AND id = ?", {key, accountId, text(r, 0)});
        for (const auto& [album, fams] : albumFamilies) {
            std::string best;
            int n = 0;
            for (const auto& [f, c] : fams)
                if (c > n) best = f, n = c;
            db_.run("UPDATE music_albums SET family = ? WHERE account_id = ? AND id = ?", {best, accountId, album});
        }
    });
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
    log::info("music", "Sorted " + std::to_string(songs.size()) + " songs into genre families in " + std::to_string(ms) + " ms");
}

std::unordered_map<std::string, std::map<std::string, double>> MusicLibrary::artistPriors() {
    std::unordered_map<std::string, std::map<std::string, double>> out;
    for (const auto& r : db_.query("SELECT artist_key, tags FROM music_artist_genres WHERE tags != '[]'", {})) {
        const Json tags = parsed(text(r, 1));
        std::vector<std::pair<std::string, double>> weighted;
        for (const auto& t : tags)
            if (t.is_array() && t.size() == 2 && t[0].is_string() && t[1].is_number())
                weighted.emplace_back(t[0].get<std::string>(), t[1].get<double>());
        auto shares = genres::sharesOf(weighted);
        if (!shares.empty()) out[text(r, 0)] = std::move(shares);
    }
    return out;
}

std::vector<std::pair<std::string, std::string>> MusicLibrary::artistsNeedingGenres(const std::string& accountId, size_t limit) {
    std::set<std::string> have;
    const long long fresh = nowSeconds() - 180LL * 24 * 3600;
    for (const auto& r : db_.query("SELECT artist_key FROM music_artist_genres WHERE fetched_at > ?", {static_cast<int64_t>(fresh)}))
        have.insert(text(r, 0));
    std::vector<taste_picker::Song> songs;
    pickerInputs(accountId, songs);
    auto all = taste_picker::artists(songs, fans(accountId));
    std::vector<const taste_picker::Artist*> known;
    for (const auto& a : all)
        if ((a.known() || a.songs >= 5) && !have.count(a.key)) known.push_back(&a);
    std::stable_sort(known.begin(), known.end(), [](const auto* x, const auto* y) { return x->weight() > y->weight(); });
    std::vector<std::pair<std::string, std::string>> out;
    for (size_t i = 0; i < known.size() && i < limit; i++) out.emplace_back(known[i]->key, known[i]->name);
    return out;
}

void MusicLibrary::storeArtistGenres(const std::string& key, const Json& tags) {
    db_.run("INSERT OR REPLACE INTO music_artist_genres (artist_key, tags, fetched_at) VALUES (?, ?, ?)",
            {key, tags.dump(), static_cast<int64_t>(nowSeconds())});
}

std::unordered_map<std::string, int> MusicLibrary::fans(const std::string& accountId) {
    std::unordered_map<std::string, int> out;
    for (const auto& r : db_.query("SELECT artist_key, fans FROM music_fans WHERE account_id = ?", {accountId}))
        out[text(r, 0)] = static_cast<int>(integer(r, 1));
    return out;
}

void MusicLibrary::pickerInputs(const std::string& accountId, std::vector<taste_picker::Song>& out) {
    for (const auto& r : db_.query("SELECT s.artist, s.album_id, s.families, COALESCE(a.artist, '') FROM music_songs s "
                                   "LEFT JOIN music_albums a ON a.account_id = s.account_id AND a.id = s.album_id "
                                   "WHERE s.account_id = ?",
                                   {accountId})) {
        taste_picker::Song s;
        s.artist = taste_picker::artistOf(text(r, 3), text(r, 0));
        s.albumId = text(r, 1);
        for (const auto& f : genres::splitTags(text(r, 2))) s.families.push_back(f);
        out.push_back(std::move(s));
    }
}

std::unordered_map<std::string, std::string> MusicLibrary::artistImages(const std::string& accountId) {
    std::unordered_map<std::string, std::string> out;
    for (const auto& r : db_.query("SELECT name, json FROM music_artists WHERE account_id = ?", {accountId})) {
        const Json j = parsed(text(r, 1));
        const std::string img = j.contains("images") && j["images"].is_object() ? j["images"].value("primary", "") : "";
        if (!img.empty()) out.emplace(taste_picker::normName(text(r, 0)), img);
    }
    return out;
}

std::string MusicLibrary::albumImage(const std::string& accountId, const std::string& albumId) {
    const auto rows = db_.query("SELECT json FROM music_albums WHERE account_id = ? AND id = ?", {accountId, albumId});
    if (rows.empty()) return {};
    const Json j = parsed(text(rows[0], 0));
    return j.contains("images") && j["images"].is_object() ? j["images"].value("primary", "") : "";
}

Json MusicLibrary::letters(const std::string& accountId, const std::string& kind, const Json& p) {
    std::string table;
    if (kind == "artists") table = "music_artists";
    else if (kind == "albums") table = "music_albums";
    else if (kind == "songs") table = "music_songs";
    else if (kind == "playlists") table = "music_playlists";
    else throw Error(ErrorCode::InvalidArgument, "Letters of what? \"" + kind + "\"");
    std::string where = "account_id = ?";
    std::vector<Database::Param> params{accountId};
    if (params::optBool(p, "favorite", false) && table != "music_playlists") where += " AND favorite = 1";
    if (const std::string f = params::optString(p, "family"); !f.empty() && (table == "music_songs" || table == "music_albums")) {
        where += " AND family = ?";
        params.emplace_back(f);
    }
    // Counted in the same order the lists use (sort_name COLLATE NOCASE), so each start is a row number there.
    Json out = Json::array();
    int at = 0;
    std::string last;
    for (const auto& r : db_.query("SELECT UPPER(SUBSTR(sort_name, 1, 1)), COUNT(*) FROM " + table + " WHERE " +
                                       where + " GROUP BY 1 ORDER BY 1 COLLATE NOCASE",
                                   params)) {
        std::string first = text(r, 0);
        const bool letter = first.size() == 1 && first[0] >= 'A' && first[0] <= 'Z';
        const std::string label = letter ? first : "#";
        if (label != last && !(label == "#" && last == "#")) {
            // "#" once, where the first non-letter is.
            bool seen = false;
            for (const auto& e : out)
                if (e["letter"] == label) seen = true;
            if (!seen) out.push_back(Json{{"letter", label}, {"start", at}});
        }
        last = label;
        at += static_cast<int>(integer(r, 1));
    }
    return Json{{"letters", out}};
}

// ---------------------------------------------------------------- favourites and plays

namespace {

// Changes one value inside each matching row's json.
void updateJson(Database& db, const std::string& table, const std::string& accountId, const std::string& id,
                const std::function<void(Json&)>& change) {
    for (const auto& r : db.query("SELECT json FROM " + table + " WHERE account_id = ? AND id = ?", {accountId, id})) {
        Json j = parsed(text(r, 0));
        change(j);
        db.run("UPDATE " + table + " SET json = ? WHERE account_id = ? AND id = ?", {j.dump(), accountId, id});
    }
}

} // namespace

void MusicLibrary::setFavorite(const std::string& accountId, const std::string& id, bool favorite) {
    db_.transaction([&] {
        for (const char* table : {"music_songs", "music_albums", "music_artists"}) {
            db_.run(std::string("UPDATE ") + table + " SET favorite = ? WHERE account_id = ? AND id = ?",
                    {favorite ? 1 : 0, accountId, id});
            updateJson(db_, table, accountId, id, [&](Json& j) { j["userData"]["favorite"] = favorite; });
        }
    });
}

void MusicLibrary::played(const std::string& accountId, const std::string& songId) {
    const std::string now = isoUtc(nowSeconds());
    db_.transaction([&] {
        db_.run("UPDATE music_songs SET play_count = play_count + 1, date_played = ? WHERE account_id = ? AND id = ?",
                {now, accountId, songId});
        updateJson(db_, "music_songs", accountId, songId, [&](Json& j) {
            Json& u = j["userData"];
            u["playCount"] = u.value("playCount", 0) + 1;
            u["lastPlayed"] = now;
        });
    });
}

// ---------------------------------------------------------------- lyrics, analysis and waveforms

Json MusicLibrary::analysis(const std::string& accountId, const std::string& songId) {
    const auto rows = db_.query("SELECT json FROM music_analysis WHERE account_id = ? AND song_id = ?", {accountId, songId});
    return rows.empty() ? Json(nullptr) : parsed(text(rows[0], 0));
}

Json MusicLibrary::song(const std::string& accountId, const std::string& id) {
    const auto rows = db_.query("SELECT json FROM music_songs WHERE account_id = ? AND id = ?", {accountId, id});
    return rows.empty() ? Json(nullptr) : parsed(text(rows[0], 0));
}

Json MusicLibrary::savedLyrics(const std::string& accountId, const std::string& songId) {
    const auto rows = db_.query("SELECT text, timed, source, fetched_at FROM music_lyrics WHERE account_id = ? AND "
                                "song_id = ?",
                                {accountId, songId});
    if (rows.empty()) return nullptr;
    return Json{{"text", text(rows[0], 0)}, {"timed", integer(rows[0], 1) != 0}, {"source", text(rows[0], 2)},
                {"fetchedAt", integer(rows[0], 3)}};
}

void MusicLibrary::saveLyrics(const std::string& accountId, const std::string& songId, const std::string& lyricsText,
                              bool timed, const std::string& source) {
    db_.run("INSERT OR REPLACE INTO music_lyrics (account_id, song_id, text, timed, source, fetched_at) VALUES "
            "(?, ?, ?, ?, ?, ?)",
            {accountId, songId, lyricsText, static_cast<int64_t>(timed ? 1 : 0), source,
             static_cast<int64_t>(nowSeconds())});
}

int MusicLibrary::storeAnalysis(const std::string& accountId, const Json& analysis) {
    const auto songs = analysis.find("songs");
    if (songs == analysis.end() || !songs->is_object()) return 0;
    int count = 0;
    db_.transaction([&] {
        db_.run("DELETE FROM music_analysis WHERE account_id = ?", {accountId});
        for (const auto& [id, values] : songs->items()) {
            if (!values.is_array() || values.size() < 4) continue;
            const int64_t wave = values.size() > 4 && values[4].is_number_integer() ? values[4].get<int64_t>() : -1;
            Json kept = Json::array({values[0], values[1], values[2], values[3]});
            db_.run("INSERT INTO music_analysis (account_id, song_id, json, wave) VALUES (?, ?, ?, ?)",
                    {accountId, id, kept.dump(), wave});
            count++;
        }
        // How well known each artist is (the analyzer's popularity script adds Deezer fan counts).
        if (const auto artists = analysis.find("artists"); artists != analysis.end() && artists->is_object()) {
            db_.run("DELETE FROM music_fans WHERE account_id = ?", {accountId});
            std::unordered_map<std::string, int64_t> best;
            for (const auto& [name, fans] : artists->items()) {
                if (!fans.is_number()) continue;
                const std::string key = taste_picker::normName(name);
                if (!key.empty()) best[key] = std::max(best[key], fans.get<int64_t>());
            }
            for (const auto& [key, fans] : best)
                db_.run("INSERT INTO music_fans (account_id, artist_key, fans) VALUES (?, ?, ?)", {accountId, key, fans});
        }
    });
    return count;
}

int MusicLibrary::waveRecord(const std::string& accountId, const std::string& songId) {
    const auto rows = db_.query("SELECT wave FROM music_analysis WHERE account_id = ? AND song_id = ?", {accountId, songId});
    return rows.empty() ? -1 : static_cast<int>(integer(rows[0], 0));
}

std::vector<double> MusicLibrary::savedWave(const std::string& accountId, const std::string& songId) {
    const auto rows = db_.query("SELECT bars FROM music_waves WHERE account_id = ? AND song_id = ?", {accountId, songId});
    std::vector<double> out;
    if (rows.empty()) return out;
    const std::string hex = text(rows[0], 0);
    for (size_t i = 0; i + 1 < hex.size(); i += 2) {
        const int v = std::stoi(hex.substr(i, 2), nullptr, 16);
        out.push_back(std::max(0.04, v / 255.0));
    }
    return out;
}

void MusicLibrary::saveWave(const std::string& accountId, const std::string& songId, const std::string& bytes) {
    static const char* digits = "0123456789abcdef";
    std::string hex;
    for (unsigned char b : bytes) {
        hex += digits[b >> 4];
        hex += digits[b & 0xf];
    }
    db_.run("INSERT OR REPLACE INTO music_waves (account_id, song_id, bars) VALUES (?, ?, ?)", {accountId, songId, hex});
}

// ---------------------------------------------------------------- the listening log and the block list

void MusicLibrary::recordListen(const std::string& accountId, const std::string& songId, int64_t playedMs,
                                int64_t durationMs, bool finished) {
    // Under a second isn't a listen either way (a tap through the queue).
    if (!finished && playedMs < 1000) return;
    // As the Sonica app counts them: left within 30 seconds and before 40% of the song is a skip.
    const bool skipped = !finished && playedMs < 30000 && (durationMs <= 0 || playedMs < durationMs * 4 / 10);
    db_.run("INSERT INTO music_listens (account_id, song_id, at, played_ms, duration_ms, skipped) VALUES (?, ?, ?, ?, ?, ?)",
            {accountId, songId, static_cast<int64_t>(nowSeconds()), playedMs, durationMs, static_cast<int64_t>(skipped ? 1 : 0)});
}

void MusicLibrary::block(const std::string& accountId, const std::string& kind, const std::string& id,
                         const std::string& name) {
    if (kind != "song" && kind != "artist") throw Error(ErrorCode::InvalidArgument, "Block a song or an artist");
    db_.run("INSERT OR REPLACE INTO music_blocked (account_id, kind, id, name, at) VALUES (?, ?, ?, ?, ?)",
            {accountId, kind, id, name, static_cast<int64_t>(nowSeconds())});
}

void MusicLibrary::unblock(const std::string& accountId, const std::string& kind, const std::string& id) {
    if (kind != "song" && kind != "artist" && kind != "skips")
        throw Error(ErrorCode::InvalidArgument, "Unblock a song or an artist, or let a skipped song back in");
    db_.run("DELETE FROM music_blocked WHERE account_id = ? AND kind = ? AND id = ?", {accountId, kind, id});
    // Remembered, so the other devices let it back in too (and "skips": the skips before now don't count).
    db_.run("INSERT OR REPLACE INTO music_unblocked (account_id, kind, id, at) VALUES (?, ?, ?, ?)",
            {accountId, kind, id, static_cast<int64_t>(nowSeconds())});
}

// ---------------------------------------------------------------- the taste across devices

Json MusicLibrary::tasteExport(const std::string& accountId, const std::string& deviceName) {
    // The newest listens heard here (two years at most), songs as numbers into a list, times as steps from the last.
    std::vector<Database::Row> rows = db_.query(
        "SELECT song_id, at, played_ms, duration_ms, skipped FROM music_listens WHERE account_id = ? AND device = '' "
        "AND at > ? ORDER BY at DESC LIMIT 3000",
        {accountId, static_cast<int64_t>(nowSeconds() - 2 * 365 * 86400LL)});
    std::reverse(rows.begin(), rows.end());
    Json songs = Json::array(), listens = Json::array();
    std::unordered_map<std::string, int> index;
    long long last = 0;
    for (const auto& r : rows) {
        const std::string id = text(r, 0);
        auto it = index.find(id);
        if (it == index.end()) {
            it = index.emplace(id, static_cast<int>(songs.size())).first;
            songs.push_back(id);
        }
        const long long at = integer(r, 1);
        listens.push_back(Json::array({it->second, at - last, (integer(r, 2) + 500) / 1000, (integer(r, 3) + 500) / 1000, integer(r, 4)}));
        last = at;
    }
    Json blocks = Json::array(), unblocks = Json::array();
    for (const auto& r : db_.query("SELECT kind, id, name, at FROM music_blocked WHERE account_id = ?", {accountId}))
        blocks.push_back(Json::array({text(r, 0), text(r, 1), text(r, 2), integer(r, 3)}));
    for (const auto& r : db_.query("SELECT kind, id, at FROM music_unblocked WHERE account_id = ?", {accountId}))
        unblocks.push_back(Json::array({text(r, 0), text(r, 1), integer(r, 2)}));
    return Json{{"v", 1}, {"device", deviceName}, {"songs", songs}, {"listens", listens}, {"blocks", blocks}, {"unblocks", unblocks}};
}

int MusicLibrary::tasteImport(const std::string& accountId, const std::string& deviceId, const Json& payload) {
    if (!payload.is_object() || payload.value("v", 0) != 1 || deviceId.empty()) return 0;
    int added = 0;
    db_.transaction([&] {
        const Json songs = payload.value("songs", Json::array());
        long long at = 0;
        for (const auto& l : payload.value("listens", Json::array())) {
            if (!l.is_array() || l.size() < 5 || !l[0].is_number_integer()) continue;
            const auto i = l[0].get<int64_t>();
            at += l[1].is_number() ? l[1].get<long long>() : 0;
            if (i < 0 || static_cast<size_t>(i) >= songs.size() || !songs[static_cast<size_t>(i)].is_string()) continue;
            const std::string id = songs[static_cast<size_t>(i)].get<std::string>();
            const int64_t played = (l[2].is_number() ? l[2].get<int64_t>() : 0) * 1000;
            const int64_t duration = (l[3].is_number() ? l[3].get<int64_t>() : 0) * 1000;
            const int64_t skipped = l[4].is_number() && l[4].get<int64_t>() != 0 ? 1 : 0;
            added += db_.run("INSERT INTO music_listens (account_id, song_id, at, played_ms, duration_ms, skipped, device) "
                             "SELECT ?, ?, ?, ?, ?, ?, ? WHERE NOT EXISTS (SELECT 1 FROM music_listens WHERE account_id = ? "
                             "AND song_id = ? AND at = ? AND device = ?)",
                             {accountId, id, static_cast<int64_t>(at), played, duration, skipped, deviceId, accountId, id,
                              static_cast<int64_t>(at), deviceId});
        }
        // Blocks and unblocks: the latest of the two wins, wherever it was done.
        const auto unblockedAt = [&](const std::string& kind, const std::string& id) {
            const auto rows = db_.query("SELECT at FROM music_unblocked WHERE account_id = ? AND kind = ? AND id = ?", {accountId, kind, id});
            return rows.empty() ? -1LL : integer(rows[0], 0);
        };
        for (const auto& u : payload.value("unblocks", Json::array())) {
            if (!u.is_array() || u.size() < 3 || !u[0].is_string() || !u[1].is_string() || !u[2].is_number()) continue;
            const std::string kind = u[0], id = u[1];
            const long long when = u[2].get<long long>();
            if (when <= unblockedAt(kind, id)) continue;
            db_.run("INSERT OR REPLACE INTO music_unblocked (account_id, kind, id, at) VALUES (?, ?, ?, ?)",
                    {accountId, kind, id, static_cast<int64_t>(when)});
            db_.run("DELETE FROM music_blocked WHERE account_id = ? AND kind = ? AND id = ? AND at <= ?",
                    {accountId, kind, id, static_cast<int64_t>(when)});
        }
        for (const auto& b : payload.value("blocks", Json::array())) {
            if (!b.is_array() || b.size() < 4 || !b[0].is_string() || !b[1].is_string() || !b[3].is_number()) continue;
            const std::string kind = b[0], id = b[1];
            if (kind != "song" && kind != "artist") continue;
            const long long when = b[3].get<long long>();
            if (when <= unblockedAt(kind, id)) continue;
            db_.run("INSERT OR IGNORE INTO music_blocked (account_id, kind, id, name, at) VALUES (?, ?, ?, ?, ?)",
                    {accountId, kind, id, b[2].is_string() ? b[2].get<std::string>() : std::string(), static_cast<int64_t>(when)});
        }
    });
    return added;
}

Json MusicLibrary::blocked(const std::string& accountId) {
    Json out = Json::array();
    for (const auto& r : db_.query("SELECT kind, id, name, at FROM music_blocked WHERE account_id = ? ORDER BY at DESC",
                                   {accountId}))
        out.push_back(Json{{"kind", text(r, 0)}, {"id", text(r, 1)}, {"name", text(r, 2)}, {"at", integer(r, 3)}});
    return Json{{"blocked", out}};
}

// ---------------------------------------------------------------- For You

void MusicLibrary::mixInputs(const std::string& accountId, mixes::Inputs& out) {
    // Your playlists: which songs, and how many playlists each is in.
    std::unordered_map<std::string, int> inPlaylists;
    {
        std::string current;
        for (const auto& r : db_.query("SELECT playlist_id, song_id FROM music_playlist_songs WHERE account_id = ? "
                                       "ORDER BY playlist_id, position",
                                       {accountId})) {
            if (out.playlists.empty() || text(r, 0) != current) out.playlists.emplace_back(), current = text(r, 0);
            out.playlists.back().push_back(text(r, 1));
        }
        for (const auto& pl : out.playlists)
            for (const auto& id : std::set<std::string>(pl.begin(), pl.end())) inPlaylists[id]++;
    }
    for (const auto& r : db_.query(
             "SELECT s.id, s.name, s.artist, s.album_id, s.genres, s.date_created, s.favorite, s.play_count, "
             "COALESCE(a.year, 0), an.json, s.families, s.album, s.runtime_ms, COALESCE(a.favorite, 0) FROM music_songs s "
             "LEFT JOIN music_albums a ON a.account_id = s.account_id "
             "AND a.id = s.album_id LEFT JOIN music_analysis an ON an.account_id = s.account_id AND an.song_id = s.id "
             "WHERE s.account_id = ?",
             {accountId})) {
        mixes::Song m;
        m.id = text(r, 0);
        m.name = text(r, 1);
        const std::string artists = text(r, 2);
        m.artist = artists.substr(0, artists.find(", "));
        m.artistKey = mixes::artistKeyOf(m.artist);
        // The other credited artists ("A, B, C").
        for (size_t at = artists.find(", "); at != std::string::npos;) {
            const size_t next = artists.find(", ", at + 2);
            const std::string other = mixes::artistKeyOf(artists.substr(at + 2, next == std::string::npos ? std::string::npos : next - at - 2));
            if (!other.empty() && other != m.artistKey) m.withArtists.push_back(other);
            at = next;
        }
        m.album = text(r, 11);
        m.durationMs = integer(r, 12);
        m.albumFavorite = integer(r, 13) != 0;
        if (auto it = inPlaylists.find(m.id); it != inPlaylists.end()) m.playlists = it->second;
        m.pickKey = taste_picker::normName(m.artist);
        m.albumId = text(r, 3);
        m.genres = mixes::genresOf(text(r, 4));
        if (!m.genres.empty()) m.genre = m.genres.front();
        m.added = text(r, 5);
        m.favorite = integer(r, 6) != 0;
        m.plays = static_cast<int>(integer(r, 7));
        m.year = static_cast<int>(integer(r, 8));
        if (const std::string a = text(r, 9); !a.empty()) {
            const Json j = parsed(a);
            if (j.is_array() && j.size() >= 2 && j[0].is_number() && j[1].is_number()) {
                m.bpm = j[0].get<double>();
                m.energy = j[1].get<double>();
            }
        }
        m.families = genres::splitTags(text(r, 10));
        out.songs.push_back(std::move(m));
    }
    for (const auto& r : db_.query("SELECT song_id, at, played_ms, duration_ms, skipped, device FROM music_listens WHERE "
                                   "account_id = ? ORDER BY at",
                                   {accountId}))
        out.listens.push_back(mixes::Listen{text(r, 0), integer(r, 1), integer(r, 2), integer(r, 3), integer(r, 4) != 0, text(r, 5)});
    for (const auto& r : db_.query("SELECT name, id, favorite, json FROM music_artists WHERE account_id = ?", {accountId})) {
        const std::string key = mixes::artistKeyOf(text(r, 0));
        if (integer(r, 2) != 0) out.favoriteArtists.insert(key);
        const Json j = parsed(text(r, 3));
        const std::string img = j.contains("images") && j["images"].is_object() ? j["images"].value("primary", "") : "";
        out.artistIds.emplace(key, std::make_pair(text(r, 1), img));
    }
    for (const auto& r : db_.query("SELECT id, at FROM music_unblocked WHERE account_id = ? AND kind = 'skips'", {accountId}))
        out.forgiven[text(r, 0)] = integer(r, 1);
    for (const auto& r : db_.query("SELECT kind, id FROM music_blocked WHERE account_id = ?", {accountId}))
        (text(r, 0) == "artist" ? out.blockedArtists : out.disliked).insert(text(r, 0) == "artist" ? mixes::artistKeyOf(text(r, 1)) : text(r, 1));
    for (const auto& r : db_.query("SELECT id FROM music_songs WHERE account_id = ? AND date_played != '' ORDER BY "
                                   "date_played DESC LIMIT 200",
                                   {accountId}))
        out.recent.push_back(text(r, 0));
}

Json MusicLibrary::songsById(const std::string& accountId, const std::vector<std::string>& ids) {
    Json out = Json::array();
    for (const auto& id : ids) {
        const auto rows = db_.query("SELECT json FROM music_songs WHERE account_id = ? AND id = ?", {accountId, id});
        if (!rows.empty()) out.push_back(parsed(text(rows[0], 0)));
    }
    return out;
}

} // namespace finstack
