#pragma once

// A pretend Jellyfin for the tests: answers the core's requests from the fixture files, and records what it was
// asked, so tests can check both directions.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "firefin/http.hpp"
#include "firefin/json.hpp"
#include "firefin/stream.hpp"

namespace fftest {

inline std::string fixture(const std::string& name) {
    std::ifstream in(std::string(FIREFIN_FIXTURES) + "/" + name, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

inline bool startsWith(const std::string& s, const std::string& prefix) { return s.rfind(prefix, 0) == 0; }

// The value of one query parameter, still percent-encoded ("" when absent).
inline std::string queryValue(const std::string& url, const std::string& key) {
    const auto q = url.find('?');
    if (q == std::string::npos) return {};
    std::string rest = url.substr(q + 1);
    size_t at = 0;
    while (at <= rest.size()) {
        size_t amp = rest.find('&', at);
        if (amp == std::string::npos) amp = rest.size();
        const std::string pair = rest.substr(at, amp - at);
        const auto eq = pair.find('=');
        if (eq != std::string::npos && pair.substr(0, eq) == key) return pair.substr(eq + 1);
        at = amp + 1;
    }
    return {};
}

struct FakeJellyfin : firefin::HttpTransport {
    static constexpr const char* kToken = "6c2f1d7e9b8a4c3d2e1f0a9b8c7d6e5f";
    static constexpr const char* kUserId = "0f1e2d3c4b5a69788796a5b4c3d2e1f0";
    static constexpr const char* kMoviesLibrary = "f137a2dd21bbc1b99aa5c0f6bf02a805";
    static constexpr const char* kShowsLibrary = "a656b907eb3a73532e40e44b968d0225";
    static constexpr const char* kMusicLibrary = "7e64e319657a9516ec78490da03edccb";
    // The music library: 6 artists, 30 albums (album-01 .. album-30, album k by artist-((k-1)%6+1), from 1990+k),
    // 21 songs each over two discs (song-0101 .. song-3021); track 5 also features the next artist.
    static constexpr int kArtists = 6;
    static constexpr int kAlbums = 30;
    static constexpr int kSongsPerAlbum = 21;
    int64_t songTicks = 8000000;  // 0.8 s

    std::string base = "http://192.168.1.20:8096";
    std::string password = "hunter2";
    std::string productName = "Jellyfin Server";
    bool offline = false;              // every request fails as if the server were off
    bool tokenRevoked = false;         // the token stops working
    bool legacy = false;               // a Jellyfin 10.8: the 10.9 routes answer 404
    bool transcode = false;            // PlaybackInfo says the file must be converted
    bool nextUpEmpty = false;          // nothing in progress
    bool quickConnectApproved = false; // someone typed the code on a signed-in device
    bool quickConnectGetOnly = false;  // a Jellyfin 10.8: /QuickConnect/Initiate is a GET
    bool favorite = false;             // the movie's favourite flag, changed by the client
    int dropNext = 0;                  // the next this many requests get no answer, as if the server were slow
    std::set<std::string> changed;     // music asked for with minDateLastSaved: only these ids
    std::set<std::string> userChanged; // music asked for with minDateLastSavedForUser: only these ids
    std::set<std::string> removed;     // music deleted from the server
    std::string renamedSong;           // this song's name ends " (live)"
    // The user's playlists of songs: id → (name, entries as "entryId:songId").
    std::map<std::string, std::pair<std::string, std::vector<std::string>>> playlists{
        {"pl-road", {"Road trip", {"e1:song-0101", "e2:song-0205", "e3:song-0101"}}},
        {"pl-calm", {"Calm", {"e4:song-0303"}}}};
    int nextEntry = 10;
    bool analyzer = false;             // the server offers the music analyzer's results at /jellywave/
    firefin::Json analysisSongs;      // the analyzer's songs (id → [bpm, energy, beat ms, first beat ms, wave]) when set
    int spoken = 0;                    // lines the PC voice was asked to make
    std::string lastSpoken;            // the last line's text, and the voice and mood it was asked in
    std::string lastVoice, lastMood;
    bool voiceDown = false;            // the PC voice fails (503), as when it can't load
    bool sidecar = false;              // the PC is Sidecar: its picker lines come in /voices
    bool voiceFallback = false;        // Sidecar's graphics card is busy: its fallback voice answers
    int warmed = 0;                    // /warm asked
    int stemsAsked = 0;                // Sing mode's PC vocals asked for
    int lrclibAsks = 0;                // requests that reached LRCLIB
    int musicbrainzAsks = 0;           // artist lookups on MusicBrainz
    firefin::Json displayPrefs = {{"Id", "jellywave"}, {"CustomPrefs", firefin::Json::object()}};
    firefin::Json sessions = firefin::Json::array();  // GET /Sessions: the apps signed in to the server
    int capabilities = 0;              // times an app said what it can do
    std::vector<std::string> sessionCommands;  // commands sent to other devices (path and query)
    std::vector<firefin::HttpRequest> seen;
    std::mutex mutex;

    firefin::HttpResponse send(const firefin::HttpRequest& r) override {
        std::lock_guard<std::mutex> lock(mutex);
        seen.push_back(r);
        firefin::HttpResponse out;
        // ---- the radio directory: one plain station, one HLS-only
        if (startsWith(r.url, "https://all.api.radio-browser.info/json/stations/")) {
            return reply(200, R"([{"stationuuid":"u1","name":"Jazz FM","url":"http://jazz/stream","url_resolved":"http://jazz/stream.mp3",)"
                              R"("favicon":"http://jazz/logo.png","tags":"jazz,smooth","country":"Norway","codec":"MP3","bitrate":128,"hls":0},)"
                              R"({"stationuuid":"u2","name":"HLS Only","url_resolved":"http://x/live.m3u8","hls":1}])");
        }
        // ---- AutoEQ's files on GitHub: two headphones in the index, one correction
        if (startsWith(r.url, "https://raw.githubusercontent.com/jaakkopasanen/AutoEq/master/results/")) {
            const std::string file = r.url.substr(std::string("https://raw.githubusercontent.com/jaakkopasanen/AutoEq/master/results/").size());
            if (file == "INDEX.md")
                return reply(200, "# Index\n- [Sennheiser HD 600](./oratory1990/over-ear/Sennheiser%20HD%20600) by oratory1990 on over-ear\n"
                                  "- [Samsung Galaxy Buds3 Pro](./crinacle/in-ear/Samsung%20Galaxy%20Buds3%20Pro) by crinacle on in-ear\n");
            if (file == "oratory1990/over-ear/Sennheiser%20HD%20600/Sennheiser%20HD%20600%20ParametricEQ.txt")
                return reply(200, "Preamp: -6.2 dB\nFilter 1: ON LSC Fc 105 Hz Gain 5.6 dB Q 0.70\n"
                                  "Filter 2: ON PK Fc 2100 Hz Gain -3.1 dB Q 1.40\nFilter 3: ON HSC Fc 10000 Hz Gain 2.0 dB Q 0.70\n");
            return reply(404, "");
        }
        // ---- LRCLIB (a different host, no token): timed lyrics for song-0102 only
        if (startsWith(r.url, "https://musicbrainz.org/ws/2/artist/")) {
            musicbrainzAsks++;
            if (r.url.find("Artist%203") != std::string::npos)
                return reply(200, firefin::Json{{"artists", {{{"name", "Artist 3"}, {"score", 100},
                    {"tags", {{{"name", "hip hop"}, {"count", 10}}, {{"name", "rock"}, {"count", 1}}, {{"name", "seen live"}, {"count", 4}}}}}}}}.dump());
            return reply(200, firefin::Json{{"artists", firefin::Json::array()}}.dump());
        }
        if (startsWith(r.url, "https://lrclib.net/api/")) {
            lrclibAsks++;
            if (r.url.find("track_name=Song%2001-02") != std::string::npos && startsWith(r.url, "https://lrclib.net/api/get"))
                return reply(200, firefin::Json{{"trackName", "Song 01-02"}, {"artistName", "Artist 1"},
                                                 {"syncedLyrics", "[00:01.00]From LRCLIB\n[00:02.50]Second line"}}.dump());
            if (startsWith(r.url, "https://lrclib.net/api/search")) return reply(200, "[]");
            return reply(404, "");
        }

        if (offline || !startsWith(r.url, base)) {
            out.error = "Could not establish connection";
            return out;
        }
        if (dropNext > 0) {
            dropNext--;
            out.error = "Read timed out";
            return out;
        }
        const std::string full = r.url.substr(base.size());
        const std::string path = full.substr(0, full.find('?'));
        const std::string& m = r.method;
        const std::string users = std::string("/Users/") + kUserId;

        // ---- no sign-in needed
        if (path == "/System/Info/Public") {
            std::string body = fixture("jellyfin/system_info_public.json");
            const std::string from = "\"Jellyfin Server\"";
            body.replace(body.find(from), from.size(), "\"" + productName + "\"");
            return reply(200, body);
        }
        if (path == "/Users/AuthenticateByName" && m == "POST") {
            if (r.body.find("\"Pw\":\"" + password + "\"") == std::string::npos) return reply(401, "");
            return reply(200, fixture("jellyfin/authenticate_by_name.json"));
        }
        if (path == "/QuickConnect/Enabled") return reply(200, "true");
        if (path == "/QuickConnect/Initiate") {
            if (quickConnectGetOnly && m != "GET") return reply(405, "");
            if (!quickConnectGetOnly && m != "POST") return reply(405, "");
            return reply(200, fixture("jellyfin/quick_connect_initiate.json"));
        }
        if (path == "/QuickConnect/Connect") {
            if (queryValue(full, "secret") != "5ecre75ecre75ecre75ecre75ecre75e") return reply(404, "");
            return reply(200, std::string("{\"Authenticated\":") + (quickConnectApproved ? "true" : "false") + "}");
        }
        if (path == "/Users/AuthenticateWithQuickConnect" && m == "POST") {
            if (!quickConnectApproved || r.body.find("5ecre75ecre75ecre75ecre75ecre75e") == std::string::npos)
                return reply(400, "");
            return reply(200, fixture("jellyfin/authenticate_by_name.json"));
        }

        // ---- everything else needs the token
        if (tokenRevoked || authToken(r) != kToken) return reply(401, "");
        if (path == "/jellywave/analysis.json") {
            if (!analyzer) return reply(404, "");
            for (const auto& [k, v] : r.headers)
                if (k == "If-None-Match" && v == "\"v1\"") return reply(304, "");
            firefin::HttpResponse a = reply(200, firefin::Json{{"version", 1}, {"waves", "waves-0123456789abcdef.bin"}, {"bars", 140},
                {"songs", analysisSongs.is_object() ? analysisSongs
                                                    : firefin::Json{{"song-0101", {120, 0.5, 500, 10, 0}}, {"song-0102", {90, 0.3, 666, 20, 1}}}}}.dump());
            a.headers.emplace_back("ETag", "\"v1\"");
            return a;
        }
        // The PC companion's DJ voices.
        if (path == "/jellywave/voice/voices") {
            if (!analyzer) return reply(404, "");
            firefin::Json j{{"voices", {{{"id", "ava"}, {"name", "Ava"}, {"v", 3}}}}};
            if (sidecar) j["samples"] = {{"normal", "Hi there, {N} here. Ready when you are."}, {"hype", "{N}! Let's go!"}};
            return reply(200, j.dump());
        }
        if (path == "/jellywave/voice/warm" && m == "POST") {
            if (!analyzer) return reply(404, "");
            warmed++;
            return reply(200, R"({"ok":true,"loaded":false})");
        }
        if (path == "/jellywave/voice/karaoke/stems" && m == "POST") {
            if (!analyzer) return reply(404, "");
            const bool first = r.body.find("song-0101") != std::string::npos && stemsAsked++ == 0;
            if (first) return reply(200, firefin::Json{{"state", "working"}, {"progress", 0.4}}.dump());
            const std::string id = r.body.find("song-0101") != std::string::npos ? "song-0101" : "other";
            return reply(200, firefin::Json{{"state", "done"}, {"file", "file/" + id + ".wav"}}.dump());
        }
        if (path == "/jellywave/voice/speak" && m == "POST") {
            if (!analyzer) return reply(404, "");
            spoken++;
            const firefin::Json asked = firefin::Json::parse(r.body);
            lastSpoken = asked.value("text", std::string());
            lastVoice = asked.value("voice", std::string());
            lastMood = asked.value("mood", std::string());
            if (voiceDown) return reply(503, "");
            std::string wav = "RIFF";
            wav += std::string("\x24\x00\x00\x00", 4) + "WAVEfmt " + std::string("\x10\x00\x00\x00\x01\x00\x01\x00\x80\x3e\x00\x00\x00\x7d\x00\x00\x02\x00\x10\x00", 20);
            wav += "data" + std::string("\x04\x00\x00\x00\x00\x00\x00\x00", 8);
            firefin::HttpResponse a = reply(200, wav);
            if (voiceFallback) a.headers.emplace_back("X-Voice-Fallback", "kokoro");
            return a;
        }
        if (path == "/jellywave/waves-0123456789abcdef.bin") {
            std::string range;
            for (const auto& [k, v] : r.headers)
                if (k == "Range") range = v;
            if (range != "bytes=140-279") return reply(200, std::string(280, 'x'));
            firefin::HttpResponse w = reply(206, std::string(140, static_cast<char>(255)));
            return w;
        }
        if (startsWith(path, "/Audio/") && path.size() > 14 && path.substr(path.size() - 7) == "/Lyrics") {
            if (path != "/Audio/song-0101/Lyrics") return reply(404, "");
            return reply(200, firefin::Json{{"Lyrics", firefin::Json::array({
                {{"Text", "Hello there"}, {"Start", 10000000}},
                {{"Text", "General Kenobi"}, {"Start", 35000000}, {"Cues", firefin::Json::array({{{"Position", 8}, {"Start", 36000000}}})}}})}}.dump());
        }
        if (path == "/Sessions/Logout") return reply(204, "");
        if (startsWith(path, "/Sessions/Playing")) return reply(204, "");
        // Connect: the user's other devices, and commands sent to them.
        if (path == "/Sessions" && m == "GET") return reply(200, sessions.dump());
        if (path == "/Sessions/Capabilities/Full" && m == "POST") {
            capabilities++;
            return reply(204, "");
        }
        if (startsWith(path, "/Sessions/") && m == "POST") {
            sessionCommands.push_back(full);
            return reply(204, "");
        }

        if (path == "/UserViews" && !legacy) return reply(200, fixture("jellyfin/user_views.json"));
        if (path == users + "/Views") return reply(200, fixture("jellyfin/user_views.json"));

        if ((path == "/UserItems/Resume" && !legacy) || path == users + "/Items/Resume")
            return reply(200, fixture("jellyfin/resume.json"));
        if (path == "/Shows/NextUp")
            return reply(200, nextUpEmpty ? R"({"Items":[],"TotalRecordCount":0})" : fixture("jellyfin/next_up.json"));
        if ((path == "/Items/Latest" && !legacy) || path == users + "/Items/Latest") {
            const std::string parent = queryValue(full, "parentId");
            if (parent == kMoviesLibrary) return reply(200, fixture("jellyfin/latest_movies.json"));
            if (parent == kShowsLibrary) return reply(200, fixture("jellyfin/latest_shows.json"));
            return reply(200, "[]");
        }
        if (path == "/Artists/AlbumArtists") return reply(200, musicPage(full, "MusicArtist").dump());
        if (path == "/Playlists" && m == "POST") {
            const auto body = firefin::Json::parse(r.body);
            const std::string id = "pl-" + std::to_string(nextEntry++);
            std::vector<std::string> entries;
            for (const auto& s : body.value("Ids", firefin::Json::array()))
                entries.push_back("e" + std::to_string(nextEntry++) + ":" + s.get<std::string>());
            playlists[id] = {body.value("Name", std::string()), entries};
            return reply(200, firefin::Json{{"Id", id}}.dump());
        }
        if (startsWith(path, "/Playlists/") && path.size() > 6 && path.substr(path.size() - 6) == "/Items") {
            const std::string id = path.substr(11, path.size() - 17);
            auto it = playlists.find(id);
            if (it == playlists.end()) return reply(404, "");
            auto& entries = it->second.second;
            if (m == "POST") {
                std::string ids = queryValue(full, "ids");
                for (size_t at; (at = ids.find("%2C")) != std::string::npos;) ids.replace(at, 3, ",");
                for (size_t start = 0; start <= ids.size();) {
                    const size_t end = std::min(ids.find(',', start), ids.size());
                    if (end > start) entries.push_back("e" + std::to_string(nextEntry++) + ":" + ids.substr(start, end - start));
                    start = end + 1;
                }
                return reply(204, "");
            }
            if (m == "DELETE") {
                std::string gone = queryValue(full, "entryIds");
                for (size_t at; (at = gone.find("%2C")) != std::string::npos;) gone.replace(at, 3, ",");
                std::vector<std::string> kept;
                for (const auto& e : entries)
                    if (("," + gone + ",").find("," + e.substr(0, e.find(':')) + ",") == std::string::npos) kept.push_back(e);
                entries = kept;
                return reply(204, "");
            }
            firefin::Json items = firefin::Json::array();
            for (const auto& e : entries) {
                const std::string song = e.substr(e.find(':') + 1);
                firefin::Json j = songJson(std::stoi(song.substr(5, 2)), std::stoi(song.substr(7, 2)));
                j["PlaylistItemId"] = e.substr(0, e.find(':'));
                items.push_back(j);
            }
            return reply(200, firefin::Json{{"Items", items}, {"TotalRecordCount", items.size()}}.dump());
        }
        if (startsWith(path, "/Items/pl-") && m == "DELETE") {
            playlists.erase(path.substr(7));
            return reply(204, "");
        }
        if (path == "/Items" && queryValue(full, "includeItemTypes") == "Playlist") {
            firefin::Json items = firefin::Json::array();
            for (const auto& [id, p] : playlists)
                items.push_back({{"Id", id}, {"Name", p.first}, {"Type", "Playlist"}, {"IsFolder", true},
                                 {"SortName", p.first}, {"ChildCount", p.second.size()}, {"MediaType", "Audio"}});
            return reply(200, firefin::Json{{"Items", items}, {"TotalRecordCount", items.size()}}.dump());
        }
        if (path == "/Items" && queryValue(full, "parentId") == kMusicLibrary &&
            queryValue(full, "recursive") == "false") {
            // The music library's top folder: one folder per artist.
            firefin::Json items = firefin::Json::array();
            for (int a = 1; a <= kArtists; a++)
                items.push_back({{"Id", "folder-" + std::to_string(a)}, {"Name", "Artist " + std::to_string(a)},
                                 {"Type", "Folder"}, {"IsFolder", true}});
            return reply(200, firefin::Json{{"Items", items}, {"TotalRecordCount", items.size()}}.dump());
        }
        if (path == "/Items") {
            const std::string types = queryValue(full, "includeItemTypes");
            if (types == "MusicAlbum" || types == "Audio") return reply(200, musicPage(full, types).dump());
            return reply(200, fixture("jellyfin/items_movies.json"));
        }
        if (path == "/Persons") return reply(200, fixture("jellyfin/persons.json"));
        if (path == "/Genres") return reply(200, fixture("jellyfin/genres.json"));
        // The user's display preferences, where the picks and each device's taste are kept.
        if (startsWith(path, "/DisplayPreferences/")) {
            if (m == "POST") {
                displayPrefs = firefin::Json::parse(r.body);
                return reply(204, "");
            }
            return reply(200, displayPrefs.dump());
        }
        if (startsWith(path, "/Shows/") && path.size() > 8 && path.substr(path.size() - 8) == "/Seasons")
            return reply(200, fixture("jellyfin/seasons.json"));
        if (path == "/Shows/clip-series/Episodes") return reply(200, clipEpisodes().dump());
        if (startsWith(path, "/Shows/") && path.size() > 9 && path.substr(path.size() - 9) == "/Episodes")
            return reply(200, fixture("jellyfin/episodes.json"));
        if (startsWith(path, "/Items/") && path.size() > 8 && path.substr(path.size() - 8) == "/Similar")
            return reply(200, fixture("jellyfin/items_movies.json"));
        if (startsWith(path, "/Items/") && path.size() > 13 && path.substr(path.size() - 13) == "/PlaybackInfo" &&
            m == "POST")
        {
            const std::string id = path.substr(7, path.size() - 7 - 13);
            if (startsWith(id, "song-")) return reply(200, songPlaybackInfo(id).dump());
            if (startsWith(id, "clip-")) return reply(200, clipPlaybackInfo(id).dump());
            return reply(200, fixture(transcode ? "jellyfin/playback_info_transcode.json" : "jellyfin/playback_info.json"));
        }
        if (startsWith(path, "/MediaSegments/clip-"))
            return reply(200, R"({"Items":[{"Id":"s1","Type":"Intro","StartTicks":10000000,"EndTicks":25000000}]})");
        if (startsWith(path, "/MediaSegments/")) {
            if (legacy) return reply(404, "");
            return reply(200, fixture("jellyfin/media_segments.json"));
        }
        if ((startsWith(path, "/UserPlayedItems/") && !legacy) || startsWith(path, users + "/PlayedItems/")) {
            std::string body = fixture("jellyfin/user_data_played.json");
            if (m == "DELETE") body.replace(body.find("\"Played\": true"), 14, "\"Played\": false");
            return reply(200, body);
        }
        if ((startsWith(path, "/UserFavoriteItems/") && !legacy) || startsWith(path, users + "/FavoriteItems/")) {
            favorite = m == "POST";
            return reply(200, std::string("{\"IsFavorite\":") + (favorite ? "true" : "false") +
                                  ",\"Played\":true,\"PlayCount\":2,\"PlaybackPositionTicks\":0}");
        }
        if (startsWith(path, "/Items/clip-") && path.find('/', 7) == std::string::npos)
            return reply(200, clipItem(path.substr(7)).dump());
        if ((startsWith(path, "/Items/") && !legacy) || startsWith(path, users + "/Items/"))
            return reply(200, fixture("jellyfin/item_movie.json"));
        return reply(404, "");
    }

    // Emby's own header name counts too (both servers read it the same way).
    static std::string authorization(const firefin::HttpRequest& r) {
        for (const auto& [k, v] : r.headers)
            if (k == "Authorization" || k == "X-Emby-Authorization") return v;
        return {};
    }
    static std::string authToken(const firefin::HttpRequest& r) {
        const std::string a = authorization(r);
        const auto at = a.find("Token=\"");
        if (at == std::string::npos) return {};
        return a.substr(at + 7, a.find('"', at + 7) - (at + 7));
    }

    size_t count(const std::string& pathPrefix) {
        std::lock_guard<std::mutex> lock(mutex);
        size_t n = 0;
        for (const auto& r : seen)
            if (startsWith(r.url, base + pathPrefix)) ++n;
        return n;
    }

    // The last request whose path starts with pathPrefix.
    firefin::HttpRequest last(const std::string& pathPrefix) {
        std::lock_guard<std::mutex> lock(mutex);
        for (auto it = seen.rbegin(); it != seen.rend(); ++it)
            if (startsWith(it->url, base + pathPrefix)) return *it;
        return {};
    }

    static std::string two(int n) { return (n < 10 ? "0" : "") + std::to_string(n); }
    static std::string artistId(int a) { return "artist-" + std::to_string(a); }
    static std::string albumId(int k) { return "album-" + two(k); }
    static std::string songId(int k, int t) { return "song-" + two(k) + two(t); }
    static int artistOf(int k) { return (k - 1) % kArtists + 1; }

    // Every third album is Rock and Indie; the rest are Jazz.
    static firefin::Json genresOf(int k) {
        return k % 3 == 0 ? firefin::Json::array({"Rock", "Indie"}) : firefin::Json::array({"Jazz"});
    }
    firefin::Json artistJson(int a) const {
        return {{"Id", artistId(a)}, {"Name", "Artist " + std::to_string(a)}, {"Type", "MusicArtist"},
                {"SortName", "artist " + std::to_string(a)}, {"UserData", {{"IsFavorite", a == 2}}}};
    }
    firefin::Json albumJson(int k) const {
        const int a = artistOf(k);
        return {{"Id", albumId(k)}, {"Name", "Album " + two(k)}, {"Type", "MusicAlbum"}, {"IsFolder", true},
                {"SortName", "album " + two(k)}, {"ProductionYear", 1990 + k},
                {"DateCreated", "2024-01-" + two(k % 28 + 1) + "T10:00:00.0000000Z"},
                {"AlbumArtist", "Artist " + std::to_string(a)},
                {"AlbumArtists", firefin::Json::array({{{"Id", artistId(a)}, {"Name", "Artist " + std::to_string(a)}}})},
                {"ImageTags", {{"Primary", "tag" + two(k)}}}, {"UserData", {{"IsFavorite", k == 3}}},
                {"Genres", genresOf(k)}};
    }
    firefin::Json songJson(int k, int t) const {
        const int a = artistOf(k);
        firefin::Json artists = firefin::Json::array({{{"Id", artistId(a)}, {"Name", "Artist " + std::to_string(a)}}});
        if (t == 5) {
            const int b = a % kArtists + 1;
            artists.push_back({{"Id", artistId(b)}, {"Name", "Artist " + std::to_string(b)}});
        }
        return {{"Id", songId(k, t)}, {"Name", "Song " + two(k) + "-" + two(t) + (songId(k, t) == renamedSong ? " (live)" : "")},
                {"Type", "Audio"},
                // As Jellyfin writes it for songs: the disc and track first.
                {"MediaType", "Audio"}, {"SortName", "0001 - 00" + two(t) + " - song " + two(k) + two(t)}, {"AlbumId", albumId(k)},
                {"Album", "Album " + two(k)}, {"AlbumArtist", "Artist " + std::to_string(a)},
                {"AlbumPrimaryImageTag", "tag" + two(k)}, {"ArtistItems", artists},
                {"AlbumArtists", firefin::Json::array({{{"Id", artistId(a)}, {"Name", "Artist " + std::to_string(a)}}})},
                {"IndexNumber", t <= 11 ? t : t - 11}, {"ParentIndexNumber", t <= 11 ? 1 : 2},
                {"RunTimeTicks", songTicks}, {"NormalizationGain", -4.5},
                {"DateCreated", "2024-02-01T10:00:00.0000000Z"}, {"Genres", genresOf(k)},
                {"UserData", {{"PlayCount", (k * 7 + t) % 5}, {"IsFavorite", t == 1},
                              {"LastPlayedDate", t == 2 ? "2026-11-" + two(k % 28 + 1) + "T20:00:00.0000000Z" : ""}}}};
    }

    // A page of artists, albums or songs, as /Artists/AlbumArtists and /Items answer.
    firefin::Json musicPage(const std::string& full, const std::string& types) const {
        std::vector<firefin::Json> all;
        const std::string parent = queryValue(full, "parentId");
        std::string ids = queryValue(full, "ids");
        for (size_t at; (at = ids.find("%2C")) != std::string::npos;) ids.replace(at, 3, ",");
        if (types == "MusicArtist") {
            for (int a = 1; a <= kArtists; a++) all.push_back(artistJson(a));
        } else if (types == "MusicAlbum") {
            for (int k = 1; k <= kAlbums; k++)
                if (ids.empty() || ("," + ids + ",").find("," + albumId(k) + ",") != std::string::npos)
                    all.push_back(albumJson(k));
        } else {
            for (int k = 1; k <= kAlbums; k++)
                for (int t = 1; t <= kSongsPerAlbum; t++) {
                    if (startsWith(parent, "album-") && parent != albumId(k)) continue;
                    if (!ids.empty() && ("," + ids + ",").find("," + songId(k, t) + ",") == std::string::npos) continue;
                    all.push_back(songJson(k, t));
                }
        }
        const bool onlyChanged = !queryValue(full, "minDateLastSaved").empty();
        const bool onlyUserChanged = !queryValue(full, "minDateLastSavedForUser").empty();
        std::vector<firefin::Json> kept;
        for (auto& j : all) {
            const std::string id = j["Id"];
            if (removed.count(id)) continue;
            if (onlyChanged && !changed.count(id)) continue;
            if (onlyUserChanged && !userChanged.count(id)) continue;
            kept.push_back(std::move(j));
        }
        all = std::move(kept);
        const std::string si = queryValue(full, "startIndex"), li = queryValue(full, "limit");
        const size_t start = si.empty() ? 0 : std::stoul(si);
        const size_t limit = li.empty() ? all.size() : std::stoul(li);
        firefin::Json items = firefin::Json::array();
        for (size_t i = start; i < all.size() && i < start + limit; i++) items.push_back(all[i]);
        return {{"Items", items}, {"TotalRecordCount", all.size()}, {"StartIndex", start}};
    }

    // The video clip (tests/fixtures/video/clip.mkv, 4.128 s): video 0, English audio 1, Japanese audio 2, English
    // subtitles 3 inside, French subtitles 4 in a file of their own. clip-1 is a film; clip-ep1, clip-sp1 (a
    // special) and clip-ep2 are a show's episodes, in that order.
    static constexpr int64_t kClipTicks = 41280000;

    firefin::Json clipItem(const std::string& id) const {
        using firefin::Json;
        Json j{{"Id", id},
               {"Name", "Clip " + id},
               {"Type", id == "clip-1" ? "Movie" : "Episode"},
               {"RunTimeTicks", kClipTicks},
               {"MediaType", "Video"},
               {"Chapters", Json::array({Json{{"StartPositionTicks", 0}, {"Name", "Start"}},
                                         Json{{"StartPositionTicks", 20000000}, {"Name", "Middle"}}})},
               {"UserData", Json{{"Played", false}, {"PlaybackPositionTicks", 0}}}};
        if (id != "clip-1") {
            j["SeriesId"] = "clip-series";
            j["SeriesName"] = "Test show";
            j["IndexNumber"] = id == "clip-ep2" ? 2 : 1;
            j["ParentIndexNumber"] = id == "clip-sp1" ? 0 : 1;
        }
        return j;
    }

    firefin::Json clipEpisodes() const {
        firefin::Json items = firefin::Json::array();
        for (const char* id : {"clip-ep1", "clip-sp1", "clip-ep2"}) items.push_back(clipItem(id));
        return firefin::Json{{"Items", items}, {"TotalRecordCount", items.size()}};
    }

    firefin::Json clipPlaybackInfo(const std::string& id) const {
        using firefin::Json;
        Json streams = Json::array(
            {Json{{"Index", 0}, {"Type", "Video"}, {"Codec", "mpeg4"}, {"Width", 64}, {"Height", 36}},
             Json{{"Index", 1}, {"Type", "Audio"}, {"Codec", "aac"}, {"Language", "eng"}, {"Channels", 1},
                  {"DisplayTitle", "English - AAC - Mono - Default"}, {"IsDefault", true}},
             Json{{"Index", 2}, {"Type", "Audio"}, {"Codec", "aac"}, {"Language", "jpn"}, {"Channels", 1},
                  {"DisplayTitle", "Japanese - AAC - Mono"}},
             Json{{"Index", 3}, {"Type", "Subtitle"}, {"Codec", "subrip"}, {"Language", "eng"},
                  {"DisplayTitle", "English - SUBRIP"}},
             Json{{"Index", 4}, {"Type", "Subtitle"}, {"Codec", "subrip"}, {"Language", "fre"},
                  {"DisplayTitle", "French - SUBRIP - External"}, {"IsExternal", true}, {"DeliveryMethod", "External"},
                  {"DeliveryUrl", "/Videos/" + id + "/" + id + "/Subtitles/4/0/Stream.srt"}}});
        Json source{{"Id", id},
                    {"Container", "mkv"},
                    {"RunTimeTicks", kClipTicks},
                    {"SupportsDirectPlay", !transcode},
                    {"SupportsDirectStream", !transcode},
                    {"DefaultAudioStreamIndex", 1},
                    {"MediaStreams", streams}};
        if (transcode) source["TranscodingUrl"] = "/videos/" + id + "/stream.mkv?MediaSourceId=" + id;
        return Json{{"MediaSources", Json::array({source})}, {"PlaySessionId", "ps-" + id}};
    }

    firefin::Json songPlaybackInfo(const std::string& id) const {
        return {{"MediaSources", firefin::Json::array({{{"Id", id}, {"Container", "wav"}, {"Protocol", "File"},
                                                          {"RunTimeTicks", songTicks}, {"SupportsDirectPlay", true},
                                                          {"MediaStreams", firefin::Json::array()}}})},
                {"PlaySessionId", "ps-" + id}};
    }

private:
    static firefin::HttpResponse reply(int status, std::string body) {
        firefin::HttpResponse out;
        out.status = status;
        out.body = std::move(body);
        out.headers = {{"Content-Type", "application/json"}};
        return out;
    }
};

// Hands the core a transport that it owns but that forwards to a FakeJellyfin the test keeps.
// A pretend GitHub with Firefin's newest release: the API's answer to "the latest release", its checksums.txt, and
// (through streams()) its files, a range at a time.
struct FakeGitHub : firefin::HttpTransport {
    static constexpr const char* kApi = "https://api.github.com/repos/dxtchman/Firefin/releases/latest";
    std::string tag = "v0.1.9";
    std::string notes = "Faster start\nFixes for the queue";
    bool prerelease = false;
    bool draft = false;
    int apiStatus = 200;               // what the API answers with
    std::string apiBody;               // sent instead of the release when set
    bool offline = false;              // nothing answers
    std::string filesAt = "https://github.com/dxtchman/Firefin/releases/download/";  // where the files' links point
    std::map<std::string, std::string> files;  // the release's files: name → bytes
    std::string checksums;             // checksums.txt ("" → the release has none)
    bool ignoreRange = false;          // files always come whole, with 200
    long long dropAfter = -1;          // each connection to a file fails after this many bytes
    int failOpens = 0;                 // the next file requests get no answer
    int goodOpens = -1;                // after this many file requests the rest get no answer (-1: all are answered)
    std::atomic<int> slowMs{0};        // each read of a file takes this long
    // Counted on the core's threads and read by the tests meanwhile.
    std::atomic<int> apiAsks{0}, checksumAsks{0}, fileOpens{0};
    std::vector<long long> offsets;    // where each file request started
    std::vector<firefin::HttpRequest> seen;
    std::vector<firefin::Headers> fileHeaders;
    std::mutex mutex;

    std::string fileUrl(const std::string& name) const { return filesAt + tag + "/" + name; }

    firefin::Json release() const {
        firefin::Json assets = firefin::Json::array();
        for (const auto& [name, bytes] : files)
            assets.push_back({{"name", name}, {"size", bytes.size()}, {"browser_download_url", fileUrl(name)}});
        if (!checksums.empty())
            assets.push_back({{"name", "checksums.txt"}, {"size", checksums.size()}, {"browser_download_url", fileUrl("checksums.txt")}});
        return firefin::Json{{"tag_name", tag}, {"name", "Firefin " + tag}, {"body", notes}, {"draft", draft},
                              {"prerelease", prerelease}, {"assets", assets},
                              {"html_url", "https://github.com/dxtchman/Firefin/releases/tag/" + tag}};
    }

    firefin::HttpResponse send(const firefin::HttpRequest& r) override {
        std::lock_guard<std::mutex> lock(mutex);
        seen.push_back(r);
        firefin::HttpResponse out;
        if (offline) {
            out.error = "Could not establish connection";
            return out;
        }
        if (r.url == kApi) {
            apiAsks++;
            out.status = apiStatus;
            if (apiStatus == 200) out.body = apiBody.empty() ? release().dump() : apiBody;
            return out;
        }
        if (r.url == fileUrl("checksums.txt")) {
            checksumAsks++;
            out.status = checksums.empty() ? 404 : 200;
            out.body = checksums;
            return out;
        }
        out.status = 404;
        return out;
    }

    // One read of a file, which can break off part-way.
    struct Read : firefin::ByteSource {
        std::string data;
        size_t at;
        long long left;
        int slowMs;
        std::atomic<bool> cancelled{false};
        Read(std::string d, size_t a, long long l, int slow) : data(std::move(d)), at(a), left(l), slowMs(slow) {}
        long long read(void* buf, size_t n) override {
            if (slowMs > 0) std::this_thread::sleep_for(std::chrono::milliseconds(slowMs));
            if (cancelled || left == 0) return -1;
            size_t take = std::min(n, data.size() - at);
            // A little at a time, as a network gives it.
            take = std::min<size_t>(take, 4096);
            if (left > 0) take = std::min<size_t>(take, static_cast<size_t>(left));
            if (take == 0) return 0;
            std::memcpy(buf, data.data() + at, take);
            at += take;
            if (left > 0) left -= static_cast<long long>(take);
            return static_cast<long long>(take);
        }
        void cancel() override { cancelled = true; }
    };

    struct Streams : firefin::StreamTransport {
        explicit Streams(FakeGitHub& h) : hub(h) {}
        FakeGitHub& hub;
        firefin::StreamOpen open(const std::string& url, const firefin::Headers& headers, long long offset, int) override {
            std::lock_guard<std::mutex> lock(hub.mutex);
            hub.fileOpens++;
            hub.offsets.push_back(offset);
            hub.fileHeaders.push_back(headers);
            firefin::StreamOpen o;
            if (hub.offline || hub.failOpens > 0 || (hub.goodOpens >= 0 && hub.fileOpens > hub.goodOpens)) {
                if (hub.failOpens > 0) hub.failOpens--;
                o.error = "Connection refused";
                return o;
            }
            const std::string prefix = hub.filesAt + hub.tag + "/";
            const auto it = startsWith(url, prefix) ? hub.files.find(url.substr(prefix.size())) : hub.files.end();
            if (it == hub.files.end()) {
                o.status = 404;
                return o;
            }
            const long long size = static_cast<long long>(it->second.size());
            if (hub.ignoreRange || offset == 0) {
                o.status = 200;
                o.headers = {{"Content-Length", std::to_string(size)}};
                o.source = std::make_unique<Read>(it->second, 0, hub.dropAfter, hub.slowMs);
            } else if (offset >= size) {
                o.status = 416;
            } else {
                o.status = 206;
                o.headers = {{"Content-Range", "bytes " + std::to_string(offset) + "-" + std::to_string(size - 1) + "/" + std::to_string(size)},
                             {"Content-Length", std::to_string(size - offset)}};
                o.source = std::make_unique<Read>(it->second, static_cast<size_t>(offset), hub.dropAfter, hub.slowMs);
            }
            return o;
        }
    };
    std::unique_ptr<firefin::StreamTransport> streams() { return std::make_unique<Streams>(*this); }
};

struct Forward : firefin::HttpTransport {
    explicit Forward(firefin::HttpTransport& t) : target(t) {}
    firefin::HttpResponse send(const firefin::HttpRequest& r) override { return target.send(r); }
    firefin::HttpTransport& target;
};

} // namespace fftest
