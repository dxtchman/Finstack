#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "finstack/http.hpp"
#include "finstack/media.hpp"
#include "finstack/model.hpp"
#include "finstack/playback.hpp"

namespace finstack {

struct SignInResult {
    ServerInfo server;
    std::string userId;
    std::string userName;
    std::string token;
};

// A Quick Connect request: the code to type on a device that is already signed in, and the secret this device
// polls with.
struct QuickConnectCode {
    std::string code;
    std::string secret;
};

// One server type. Adding a server to Finstack means writing one of these; screens do not change.
//
// Every call that reaches the server throws Error (Network, Http, Auth, NotFound, Parse, Unsupported). Calls a
// server type can't do throw Unsupported; the defaults below do exactly that, so a new connector can start small.
class Connector {
public:
    virtual ~Connector() = default;

    virtual ServerKind kind() const = 0;
    // Whether items() can be asked for only what changed since a time (ItemQuery::changedSince); servers that
    // can't have their music copied whole each time.
    virtual bool canListChanges() const { return true; }

    // ---------------------------------------------------------------- servers and sign-in

    // Asks the server at this exact base URL who it is.
    virtual ServerInfo probe(const std::string& baseUrl) = 0;

    virtual SignInResult signIn(const ServerInfo& server, const std::string& username,
                                const std::string& password) = 0;

    // Quick Connect: sign in by approving a code on a device that is already signed in.
    virtual bool quickConnectEnabled(const ServerInfo& server);
    virtual QuickConnectCode quickConnectStart(const ServerInfo& server);
    // True once the code has been approved.
    virtual bool quickConnectCheck(const ServerInfo& server, const std::string& secret);
    virtual SignInResult quickConnectSignIn(const ServerInfo& server, const std::string& secret);

    // Tells the server the token is no longer needed. Failures are ignored by callers.
    virtual void signOut(const Session& session) = 0;

    // ---------------------------------------------------------------- libraries

    // The user's top-level libraries, with their tab assigned.
    virtual std::vector<Library> libraries(const Session& session) = 0;

    // The artwork URL for a library ("" when none). Width in pixels, 0 for the original size.
    virtual std::string libraryImageUrl(const Session& session, const Library& library, int width) = 0;

    // ---------------------------------------------------------------- browsing

    virtual ItemPage items(const Session& session, const ItemQuery& query);
    // One item with everything about it: people, studios, its files and their tracks, chapters.
    virtual MediaItem item(const Session& session, const std::string& id);
    // Started and not finished (Continue watching / listening). audio: songs and audiobooks instead of video.
    virtual std::vector<MediaItem> resume(const Session& session, int limit, bool audio);
    // The next episode of each show in progress; one show only when seriesId is given.
    virtual std::vector<MediaItem> nextUp(const Session& session, int limit, const std::string& seriesId);
    // Newest in a library (episodes are grouped into their show).
    virtual std::vector<MediaItem> latest(const Session& session, const std::string& libraryId, int limit);
    virtual std::vector<MediaItem> seasons(const Session& session, const std::string& seriesId);
    // A show's episodes, in order; one season only when seasonId is given.
    virtual std::vector<MediaItem> episodes(const Session& session, const std::string& seriesId,
                                            const std::string& seasonId);
    virtual std::vector<MediaItem> similar(const Session& session, const std::string& id, int limit);
    // Genre names in a library (for the filter list).
    virtual std::vector<std::string> genres(const Session& session, const std::string& parentId,
                                            const std::vector<ItemType>& types);

    // Returns the item's user data after the change.
    virtual UserData setPlayed(const Session& session, const std::string& id, bool played);
    virtual UserData setFavorite(const Session& session, const std::string& id, bool favorite);

    // ---------------------------------------------------------------- playlists

    // The user's playlists of songs (audio true) or of videos.
    virtual std::vector<MediaItem> playlists(const Session& session, bool audio);
    // What's in a playlist, in order; each item's playlistItemId names its entry.
    virtual std::vector<MediaItem> playlistItems(const Session& session, const std::string& playlistId);
    // Returns the new playlist's id.
    virtual std::string createPlaylist(const Session& session, const std::string& name,
                                       const std::vector<std::string>& itemIds);
    virtual void addToPlaylist(const Session& session, const std::string& playlistId,
                               const std::vector<std::string>& itemIds);
    virtual void removeFromPlaylist(const Session& session, const std::string& playlistId,
                                    const std::vector<std::string>& entryIds);
    virtual void deletePlaylist(const Session& session, const std::string& playlistId);

    // The server's own mix of songs like this song, album, artist or genre (Instant mix); empty when it has none.
    virtual std::vector<MediaItem> instantMix(const Session& session, const std::string& id, int limit);

    // ---------------------------------------------------------------- lyrics and the companion

    // A song's lyrics as the server has them, as LRC text (timed when it can be); "" when it has none.
    virtual std::string lyrics(const Session& session, const std::string& songId);
    // A request to the PC companion on the server's address (the music analyzer's results, the DJ voices and karaoke
    // at /jellywave/), signed in as the account. Servers without one answer 404. A body is sent as JSON.
    virtual HttpResponse companion(const Session& session, const std::string& path, const Headers& extra,
                                   const std::string& method = "GET", const std::string& body = "", int timeoutMs = 0);
    // A small setting kept for this user on the server, so it follows them to other devices (Jellyfin keeps it in the
    // user's display preferences, where the Sonica app keeps its own). nullopt when there's none or no place for it.
    // The headers that sign a request to the companion in, for files the player opens itself (Sing mode's stems).
    virtual Headers companionHeaders(const Session& session);
    virtual std::optional<std::string> serverPref(const Session& session, const std::string& key);
    virtual void setServerPref(const Session& session, const std::string& key, const std::string& value);
    // Every one of those settings at once (the taste from each device); nullopt when there's no place for them or
    // the server couldn't be asked.
    virtual std::optional<std::map<std::string, std::string>> serverPrefs(const Session& session);

    // ---------------------------------------------------------------- playback

    virtual PlaybackInfo playbackInfo(const Session& session, const PlaybackRequest& request);
    // A song's file as it is, without asking the server how to play it first (one round trip less before the
    // first sound), when the server's address for it is known; nothing when it has to be asked.
    virtual std::optional<PlaybackInfo> directAudio(const Session& session, const std::string& itemId);
    // Failures are the caller's to ignore: a lost report must never stop playback.
    virtual void report(const Session& session, const PlaybackReport& report);

    // ---------------------------------------------------------------- other devices (Connect)

    // The user's other apps the server has seen lately (this device left out), with what each is playing.
    virtual std::vector<RemoteSession> sessions(const Session& session);
    // The same, read from the server's own list as its socket sends it.
    virtual std::vector<RemoteSession> parseSessions(const Session& session, const Json& list);
    // Tells another app what to do: "pause", "resume", "toggle", "next", "previous", "stop", or "seek" to positionMs.
    virtual void sessionCommand(const Session& session, const std::string& sessionId, const std::string& command,
                                int64_t positionMs);
    // Has another app play these items, from startIndex at startMs.
    virtual void sessionPlay(const Session& session, const std::string& sessionId,
                             const std::vector<std::string>& itemIds, int startIndex, int64_t startMs);
    // Tells the server this app takes commands (and what it plays), so other devices list it as one to control.
    virtual void reportCapabilities(const Session& session);
    // The server's socket for this app (remote commands, the live list of sessions); "" when it has none.
    virtual std::string socketUrl(const Session& session);
    // What signs in the socket's opening request.
    virtual Headers socketHeaders(const Session& session);
};

// Picks the tab for a Jellyfin/Emby library from its collection type and name. Mixed libraries whose names say
// "game", "rom" or "emulat" go to Games, as Moonfin does.
Tab tabForCollection(const std::string& collectionType, const std::string& name);

std::unique_ptr<Connector> makeJellyfinConnector(HttpTransport& http, ClientIdentity identity);
// Navidrome and any other Subsonic server (music only).
std::unique_ptr<Connector> makeSubsonicConnector(HttpTransport& http, ClientIdentity identity);
// Plex Media Server; signed in to with a code at plex.tv/link (the Quick Connect steps).
std::unique_ptr<Connector> makePlexConnector(HttpTransport& http, ClientIdentity identity);

// Probes the URLs candidateServerUrls() suggests until one answers as a known server. Throws the most useful
// error when none does.
ServerInfo discoverServer(HttpTransport& http, const ClientIdentity& identity, const std::string& typed);

} // namespace finstack
