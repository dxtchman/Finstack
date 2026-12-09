#pragma once

#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <atomic>
#include <optional>
#include <string>

#include "firefin/connector.hpp"
#include "firefin/database.hpp"
#include "firefin/http.hpp"
#include "firefin/json.hpp"
#include "firefin/model.hpp"
#include "firefin/music.hpp"
#include "firefin/secrets.hpp"
#include "firefin/socket.hpp"
#include "firefin/stream.hpp"
#include "firefin/video.hpp"

namespace firefin {

namespace sonic {
class SoundMap;
}
class DjClips;
class DjDeck;
class Connect;
class Updates;

struct CoreConfig {
    std::string dataDir;      // ":memory:" for an in-memory database
    std::string platform;     // "android", "linux", ...
    std::string deviceName;
    std::string deviceId;     // optional
    std::string clientName = "Firefin";
    std::string clientVersion;
    std::string audioOutput = "default";  // the players' sound card: "default", or "null" for tests
    std::string videoOutput = "auto";     // "auto": video draws into the window it's given; "null" for tests
    std::string videoDir;                 // the video player's fonts (subfont.ttf), where there's no fontconfig
    int retryDelayMs = 1500;              // the first pause before asking the server again for a dropped page
    int updateCheckSec = 6 * 3600;        // how often GitHub is asked for a newer release while the app runs

    static CoreConfig fromJson(const Json& j);
};

// The core behind firefin.h: owns the database, the connectors and the command table.
class Core {
public:
    explicit Core(CoreConfig config);
    ~Core();

    // The host's HTTP; replaces the built-in client. Must be set before the first call when there is no
    // built-in client (phones, web).
    void setHttp(std::unique_ptr<HttpTransport> http);
    void setSecrets(std::unique_ptr<SecretStore> secrets);
    // The host's ranged reads for the players; replaces the built-in ones (files, and HTTP on desktops).
    void setStreams(std::unique_ptr<StreamTransport> streams);
    // The host's WebSockets (remote control); replaces the built-in ones. nullptr goes back to them.
    void setSockets(std::unique_ptr<SocketTransport> sockets);

    // Where events go (player progress, track changes...): a type and JSON. Called on core threads.
    using EventSink = std::function<void(const std::string& type, const std::string& json)>;
    void setEventSink(EventSink sink);
    // Sends an event to the host, if it listens. Safe from any thread.
    void emit(const std::string& type, const Json& data);

    // Opens a file on a server for a player.
    std::unique_ptr<ByteStream> openStream(const std::string& url, const Headers& headers);

    // Where video draws: a native window (Android: a global reference to a Surface), 0 for none. Kept for a
    // player that starts later.
    void setVideoWindow(int64_t window, int width, int height);

    // Runs a command and returns {"ok":true,"result":...} or {"ok":false,"error":{...}}. Never throws.
    Json call(const std::string& method, const Json& params);
    // The same, for text in and out (what firefin.h uses).
    std::string callText(const std::string& method, const std::string& paramsJson);

    const ClientIdentity& identity() const { return identity_; }
    Database& database() { return *db_; }

private:
    friend class Connect;
    friend class Updates;
    using Handler = std::function<Json(const Json&)>;
    void registerCommands();
    void registerMediaCommands();
    void registerMusicCommands();
    void registerVideoCommands();
    void registerConnectCommands();
    void registerUpdateCommands();
    void registerDeckCommands();
    // Connect: this device as the list shows it (what plays here), whether anything plays, what another device
    // asked of this one (a socket's Playstate, Play or GeneralCommand), and carrying playback over.
    Json selfDevice();
    bool playingHere();
    void applyRemote(const std::string& accountId, const std::string& type, const Json& data);
    Json playHere(const std::string& accountId, const std::string& sessionId);
    Json playThere(const std::string& accountId, const std::string& sessionId);
    std::shared_ptr<SocketTransport> socketTransport();
    std::shared_ptr<StreamTransport> streamTransport();
    MusicPlayer* musicPlayerIfAny();
    VideoPlayer* videoPlayerIfAny();
    MusicPlayer& musicPlayer();
    std::atomic<bool> metered_{false};  // the phone is on mobile data
    // The DJ's session and the set it keeps ready for "Switch it up" (music.dj, music.dj.switch); its background work
    // is waited for before anything else goes.
    struct DjState;
    std::shared_ptr<DjState> dj_;
    void stopDj();
    VideoPlayer& videoPlayer();
    void pauseMusic();
    void pauseVideo();
    // The DJ Deck (dj.deck.*), made on first use; releaseDeck gives the music player its output back (the decks stop)
    // when music or video is started elsewhere.
    DjDeck& deck();
    void releaseDeck();
    std::vector<Json> songsFor(const std::string& accountId, const Json& p);

    // One signed-in account, ready to talk to its server.
    struct Open {
        Account account;
        Session session;
        std::unique_ptr<Connector> connector;
    };
    Open open(const std::string& accountId);
    Json songLyrics(const std::string& accountId, const std::string& songId);
    Json songWaveform(const std::string& accountId, const std::string& songId);
    void syncAnalysis(Open& o);
    // The taste across devices (music.taste.sync): sends this device's listening log and blocks to the server and
    // adds every other device's here. {sent, received, devices}.
    Json syncTaste(Open& o, const std::string& accountId);
    // The other devices whose listening came through the server, by device id: their names.
    std::unordered_map<std::string, std::string> deviceNames(const std::string& accountId);
    std::string pcVoiceLine(const std::string& accountId, const std::string& voice, const std::string& text, int timeoutMs,
                            const std::string& mood = "normal", bool standIn = false, std::string* why = nullptr);
    bool warmPcVoice(const std::string& accountId);
    std::optional<Library> cachedLibrary(const std::string& accountId, const std::string& libraryId);

    HttpTransport& http();
    SecretStore& secrets();
    std::unique_ptr<Connector> connectorFor(ServerKind kind);
    Account account(const std::string& accountId);
    Session session(const Account& account);
    std::vector<Account> accounts();
    void saveLibraries(const std::string& accountId, const std::vector<Library>& libraries);
    // The server named by a command's "server" (from server.discover) or "address" parameter, checked usable.
    ServerInfo serverParam(const Json& p);
    // Stores a signed-in account and its token, and caches its libraries.
    Account finishSignIn(Connector& connector, const SignInResult& r);
    std::vector<Library> cachedLibraries(const std::string& accountId);

    Json getSetting(const std::string& key, const Json& fallback);
    void setSetting(const std::string& key, const Json& value);

    CoreConfig config_;
    ClientIdentity identity_;
    std::unique_ptr<Database> db_;
    std::unique_ptr<HttpTransport> http_;
    std::unique_ptr<SecretStore> secrets_;
    std::shared_ptr<StreamTransport> streams_;
    std::shared_ptr<SocketTransport> sockets_;
    EventSink eventSink_;
    std::mutex eventMutex_;
    std::mutex setupMutex_;
    std::map<std::string, Handler> commands_;
    std::unique_ptr<MusicLibrary> musicLibrary_;
    // The PC's sound map (vectors.bin) by account: read from the phone's copy on first use, refreshed by
    // music.sound.sync. Shared and never changed once made, so readers need no lock.
    std::map<std::string, std::shared_ptr<const sonic::SoundMap>> soundMaps_;
    std::mutex soundMutex_;
    std::shared_ptr<const sonic::SoundMap> soundMap(const std::string& accountId);
    std::mutex musicMutex_;
    std::mutex videoMutex_;
    int64_t videoWindow_ = 0;
    int videoWidth_ = 0;
    int videoHeight_ = 0;
    // Last, so they go first: their threads call back into everything above.
    std::unique_ptr<MusicPlayer> musicPlayer_;
    std::unique_ptr<VideoPlayer> videoPlayer_;
    // After the music player, so it goes first: the player plays the deck's mix while it has the output.
    std::mutex deckMutex_;
    std::unique_ptr<DjDeck> deck_;
    // The DJ's voice on desktops whose app doesn't play it (music.dj.play), made on first use. After the music
    // player, so it goes before it (it turns the music down and up).
    std::mutex djClipsMutex_;
    std::shared_ptr<DjClips> djClips_;
    // After the players, so it goes before them: its thread drives them.
    std::unique_ptr<Connect> connect_;
    // In-app updates (app.update.*). Last of all, so its thread stops before anything it uses goes.
    std::unique_ptr<Updates> updates_;
};

Json toJson(const ServerInfo& s);
Json toJson(const Account& a);

} // namespace firefin
