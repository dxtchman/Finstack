#include "finstack/database.hpp"

#include <sqlite3.h>

#include "finstack/error.hpp"
#include "finstack/log.hpp"

namespace finstack {
namespace {

// Numbered schema changes. Never edit one that has shipped: add the next.
const char* const kMigrations[] = {
    // 1: settings, accounts, the library cache, and the fallback secret store.
    R"sql(
        CREATE TABLE settings (
            key   TEXT PRIMARY KEY,
            value TEXT NOT NULL
        );
        CREATE TABLE accounts (
            id             TEXT PRIMARY KEY,
            server_kind    TEXT NOT NULL,
            server_id      TEXT NOT NULL,
            server_name    TEXT NOT NULL,
            server_url     TEXT NOT NULL,
            server_version TEXT NOT NULL,
            server_product TEXT NOT NULL,
            user_id        TEXT NOT NULL,
            user_name      TEXT NOT NULL,
            created_at     INTEGER NOT NULL
        );
        CREATE TABLE libraries (
            account_id      TEXT NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
            id              TEXT NOT NULL,
            name            TEXT NOT NULL,
            collection_type TEXT NOT NULL,
            tab             TEXT NOT NULL,
            image_tag       TEXT NOT NULL,
            sort_index      INTEGER NOT NULL,
            PRIMARY KEY (account_id, id)
        );
        CREATE TABLE secrets (
            key   TEXT PRIMARY KEY,
            value TEXT NOT NULL
        );
    )sql",
    // 2: the music libraries, copied from the servers so browsing them is instant (and works offline).
    R"sql(
        CREATE TABLE music_artists (
            account_id  TEXT NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
            id          TEXT NOT NULL,
            library_id  TEXT NOT NULL,
            name        TEXT NOT NULL,
            sort_name   TEXT NOT NULL,
            album_count INTEGER NOT NULL,
            favorite    INTEGER NOT NULL,
            json        TEXT NOT NULL,
            PRIMARY KEY (account_id, id)
        );
        CREATE TABLE music_albums (
            account_id   TEXT NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
            id           TEXT NOT NULL,
            library_id   TEXT NOT NULL,
            name         TEXT NOT NULL,
            sort_name    TEXT NOT NULL,
            artist       TEXT NOT NULL,
            artist_id    TEXT NOT NULL,
            year         INTEGER NOT NULL,
            date_created TEXT NOT NULL,
            favorite     INTEGER NOT NULL,
            json         TEXT NOT NULL,
            PRIMARY KEY (account_id, id)
        );
        CREATE INDEX music_albums_artist ON music_albums (account_id, artist_id);
        CREATE TABLE music_songs (
            account_id   TEXT NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
            id           TEXT NOT NULL,
            library_id   TEXT NOT NULL,
            name         TEXT NOT NULL,
            sort_name    TEXT NOT NULL,
            album_id     TEXT NOT NULL,
            album        TEXT NOT NULL,
            artist       TEXT NOT NULL,
            artist_ids   TEXT NOT NULL,
            disc         INTEGER NOT NULL,
            track        INTEGER NOT NULL,
            runtime_ms   INTEGER NOT NULL,
            date_created TEXT NOT NULL,
            favorite     INTEGER NOT NULL,
            play_count   INTEGER NOT NULL,
            json         TEXT NOT NULL,
            PRIMARY KEY (account_id, id)
        );
        CREATE INDEX music_songs_album ON music_songs (account_id, album_id);
        CREATE TABLE music_sync (
            account_id TEXT NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
            library_id TEXT NOT NULL,
            synced_at  INTEGER NOT NULL,
            artists    INTEGER NOT NULL,
            albums     INTEGER NOT NULL,
            songs      INTEGER NOT NULL,
            PRIMARY KEY (account_id, library_id)
        );
    )sql",
    // 3: genres, when each song was last played, and the server's playlists. The copies are redone whole so
    // they get the genres.
    R"sql(
        ALTER TABLE music_songs ADD COLUMN genres TEXT NOT NULL DEFAULT '';
        ALTER TABLE music_songs ADD COLUMN date_played TEXT NOT NULL DEFAULT '';
        ALTER TABLE music_albums ADD COLUMN genres TEXT NOT NULL DEFAULT '';
        CREATE INDEX music_songs_played ON music_songs (account_id, date_played);
        CREATE TABLE music_playlists (
            account_id  TEXT NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
            id          TEXT NOT NULL,
            name        TEXT NOT NULL,
            sort_name   TEXT NOT NULL,
            song_count  INTEGER NOT NULL,
            runtime_ms  INTEGER NOT NULL,
            json        TEXT NOT NULL,
            PRIMARY KEY (account_id, id)
        );
        CREATE TABLE music_playlist_songs (
            account_id  TEXT NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
            playlist_id TEXT NOT NULL,
            position    INTEGER NOT NULL,
            song_id     TEXT NOT NULL,
            entry_id    TEXT NOT NULL,
            json        TEXT NOT NULL,
            PRIMARY KEY (account_id, playlist_id, position)
        );
        DELETE FROM music_sync;
    )sql",
    // 4: lyrics found for songs, the music analyzer's measurements (tempo, energy, beats, where each song's
    // waveform is) and the waveforms fetched.
    R"sql(
        CREATE TABLE music_lyrics (
            account_id TEXT NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
            song_id    TEXT NOT NULL,
            text       TEXT NOT NULL,
            timed      INTEGER NOT NULL,
            source     TEXT NOT NULL,
            fetched_at INTEGER NOT NULL,
            PRIMARY KEY (account_id, song_id)
        );
        CREATE TABLE music_analysis (
            account_id TEXT NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
            song_id    TEXT NOT NULL,
            json       TEXT NOT NULL,
            wave       INTEGER NOT NULL,
            PRIMARY KEY (account_id, song_id)
        );
        CREATE TABLE music_waves (
            account_id TEXT NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
            song_id    TEXT NOT NULL,
            bars       TEXT NOT NULL,
            PRIMARY KEY (account_id, song_id)
        );
    )sql",
    // 5: the listening log (every song heard: played through or skipped, and when) and what not to play.
    R"sql(
        CREATE TABLE music_listens (
            account_id  TEXT NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
            song_id     TEXT NOT NULL,
            at          INTEGER NOT NULL,
            played_ms   INTEGER NOT NULL,
            duration_ms INTEGER NOT NULL,
            skipped     INTEGER NOT NULL
        );
        CREATE INDEX music_listens_song ON music_listens (account_id, song_id);
        CREATE INDEX music_listens_at ON music_listens (account_id, at);
        CREATE TABLE music_blocked (
            account_id TEXT NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
            kind       TEXT NOT NULL,
            id         TEXT NOT NULL,
            name       TEXT NOT NULL,
            at         INTEGER NOT NULL,
            PRIMARY KEY (account_id, kind, id)
        );
    )sql",
    // 6: each song's and album's genre family (worked out from the messy tags), and how well known each artist is
    // (the music analyzer's Deezer fan counts, for the first-run picker).
    R"sql(
        ALTER TABLE music_songs ADD COLUMN family TEXT NOT NULL DEFAULT '';
        ALTER TABLE music_songs ADD COLUMN families TEXT NOT NULL DEFAULT '';
        ALTER TABLE music_albums ADD COLUMN family TEXT NOT NULL DEFAULT '';
        CREATE TABLE music_fans (
            account_id TEXT NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
            artist_key TEXT NOT NULL,
            fans       INTEGER NOT NULL,
            PRIMARY KEY (account_id, artist_key)
        );
    )sql",
    // 7: what each artist plays, from MusicBrainz's voted genres (by taste_picker::normName; the same for every
    // server): tags is [[name, votes], ...], empty when MusicBrainz doesn't know them.
    R"sql(
        CREATE TABLE music_artist_genres (
            artist_key TEXT PRIMARY KEY,
            tags       TEXT NOT NULL,
            fetched_at INTEGER NOT NULL
        );
    )sql",
    // 8: the lists' name order as indexes, so a page from the middle of 40,000 songs (the letter scrubber) is
    // found at once instead of sorting them all each time.
    R"sql(
        CREATE INDEX music_songs_name ON music_songs (account_id, sort_name COLLATE NOCASE, id);
        CREATE INDEX music_albums_name ON music_albums (account_id, sort_name COLLATE NOCASE, id);
        CREATE INDEX music_artists_name ON music_artists (account_id, sort_name COLLATE NOCASE, id);
        CREATE INDEX music_songs_family ON music_songs (account_id, family);
        CREATE INDEX music_albums_family ON music_albums (account_id, family);
    )sql",
    // 9: the taste across devices: which device heard each listen ('' this one; others' come through the server),
    // and what was let back in (an unblocked song or artist, a song's skips forgiven) and when, so that follows too.
    R"sql(
        ALTER TABLE music_listens ADD COLUMN device TEXT NOT NULL DEFAULT '';
        CREATE INDEX music_listens_device ON music_listens (account_id, device, at);
        CREATE TABLE music_unblocked (
            account_id TEXT NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
            kind       TEXT NOT NULL,
            id         TEXT NOT NULL,
            at         INTEGER NOT NULL,
            PRIMARY KEY (account_id, kind, id)
        );
    )sql",
};

class Stmt {
public:
    Stmt(sqlite3* db, const std::string& sql) : db_(db) {
        if (sqlite3_prepare_v2(db, sql.c_str(), static_cast<int>(sql.size()), &stmt_, nullptr) != SQLITE_OK)
            throw Error(ErrorCode::Database, std::string("SQL error: ") + sqlite3_errmsg(db));
    }
    ~Stmt() { sqlite3_finalize(stmt_); }

    void bind(const std::vector<Database::Param>& params) {
        for (size_t i = 0; i < params.size(); ++i) {
            const int at = static_cast<int>(i + 1);
            const auto& p = params[i];
            int rc = SQLITE_OK;
            switch (p.kind) {
            case Database::Param::Kind::Null: rc = sqlite3_bind_null(stmt_, at); break;
            case Database::Param::Kind::Text:
                rc = sqlite3_bind_text(stmt_, at, p.text.c_str(), static_cast<int>(p.text.size()), SQLITE_TRANSIENT);
                break;
            case Database::Param::Kind::Int: rc = sqlite3_bind_int64(stmt_, at, p.integer); break;
            }
            if (rc != SQLITE_OK) throw Error(ErrorCode::Database, std::string("SQL bind: ") + sqlite3_errmsg(db_));
        }
    }

    // true while there is a row
    bool step() {
        const int rc = sqlite3_step(stmt_);
        if (rc == SQLITE_ROW) return true;
        if (rc == SQLITE_DONE) return false;
        throw Error(ErrorCode::Database, std::string("SQL step: ") + sqlite3_errmsg(db_));
    }

    Database::Row row() {
        Database::Row r;
        const int n = sqlite3_column_count(stmt_);
        r.reserve(n);
        for (int i = 0; i < n; ++i) {
            if (sqlite3_column_type(stmt_, i) == SQLITE_NULL) {
                r.emplace_back(std::nullopt);
            } else {
                const auto* text = reinterpret_cast<const char*>(sqlite3_column_text(stmt_, i));
                r.emplace_back(std::string(text, sqlite3_column_bytes(stmt_, i)));
            }
        }
        return r;
    }

private:
    sqlite3* db_;
    sqlite3_stmt* stmt_ = nullptr;
};

} // namespace

Database::Database(const std::string& path) {
    const int flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX;
    if (sqlite3_open_v2(path.c_str(), &db_, flags, nullptr) != SQLITE_OK) {
        std::string msg = db_ ? sqlite3_errmsg(db_) : "out of memory";
        sqlite3_close(db_);
        db_ = nullptr;
        throw Error(ErrorCode::Database, "Could not open the database at " + path + ": " + msg);
    }
    sqlite3_busy_timeout(db_, 5000);
    execLocked("PRAGMA foreign_keys = ON");
    if (path != ":memory:") execLocked("PRAGMA journal_mode = WAL");
    migrate();
}

Database::~Database() {
    if (db_) sqlite3_close(db_);
}

void Database::execLocked(const std::string& sql) {
    char* err = nullptr;
    if (sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &err) != SQLITE_OK) {
        std::string msg = err ? err : "unknown error";
        sqlite3_free(err);
        throw Error(ErrorCode::Database, "SQL error: " + msg);
    }
}

void Database::exec(const std::string& sql) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    execLocked(sql);
}

std::vector<Database::Row> Database::query(const std::string& sql, const std::vector<Param>& params) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Stmt s(db_, sql);
    s.bind(params);
    std::vector<Row> rows;
    while (s.step()) rows.push_back(s.row());
    return rows;
}

int Database::run(const std::string& sql, const std::vector<Param>& params) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Stmt s(db_, sql);
    s.bind(params);
    while (s.step()) {
    }
    return sqlite3_changes(db_);
}

int Database::schemaVersion() {
    auto rows = query("PRAGMA user_version");
    return rows.empty() || !rows[0][0] ? 0 : std::stoi(*rows[0][0]);
}

const char* Database::sqliteVersion() { return sqlite3_libversion(); }

void Database::migrate() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    const int target = static_cast<int>(sizeof kMigrations / sizeof kMigrations[0]);
    int version = schemaVersion();
    if (version > target)
        throw Error(ErrorCode::Database, "The database was made by a newer Finstack (schema " +
                                             std::to_string(version) + ")");
    while (version < target) {
        transaction([&] {
            execLocked(kMigrations[version]);
            execLocked("PRAGMA user_version = " + std::to_string(version + 1));
        });
        ++version;
        log::info("db", "Database schema now at version " + std::to_string(version));
    }
}

} // namespace finstack
