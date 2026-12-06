// Connect: the user's other devices as the server lists them, controlling them, carrying playback over to here or
// there, and (on builds with the players) this app taking commands from other devices through the server's socket.
#include <doctest.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <ctime>
#include <thread>

#include "fake_server.hpp"
#include "finstack/core.hpp"

using namespace finstack;

namespace {

template <class Fn>
bool waitUntil(Fn&& fn, int ms) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < end) {
        if (fn()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return fn();
}

// A time some seconds ago, as the server writes it.
std::string isoAgo(int seconds) {
    const std::time_t t = std::time(nullptr) - seconds;
    std::tm tm{};
#if defined(_WIN32)
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    char buf[40];
    std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%S.5000000Z", &tm);
    return buf;
}

// The PC: Finstack, playing the third of four songs, two seconds in at its last report four seconds ago.
Json pcSession() {
    return Json{{"Id", "sess-pc"},
                {"UserId", fstest::FakeJellyfin::kUserId},
                {"Client", "Finstack"},
                {"DeviceName", "Andy's PC"},
                {"DeviceId", "dev-pc"},
                {"ApplicationVersion", "0.1.60"},
                {"SupportsRemoteControl", true},
                {"PlayableMediaTypes", {"Audio", "Video"}},
                {"LastActivityDate", isoAgo(1)},
                {"LastPlaybackCheckIn", isoAgo(4)},
                {"PlaylistItemId", "e3"},
                {"PlayState", {{"PositionTicks", 20000000}, {"IsPaused", false}, {"RepeatMode", "RepeatAll"},
                               {"PlaybackOrder", "Default"}, {"VolumeLevel", 80}}},
                {"NowPlayingItem", {{"Id", "song-0103"}, {"Name", "Song 01-03"}, {"Type", "Audio"}, {"MediaType", "Audio"},
                                    {"Album", "Album 01"}, {"AlbumId", "album-01"}, {"AlbumPrimaryImageTag", "tag01"},
                                    {"ArtistItems", {{{"Id", "artist-1"}, {"Name", "Artist 1"}}}},
                                    {"RunTimeTicks", 300000000}}},
                {"NowPlayingQueue", {{{"Id", "song-0101"}, {"PlaylistItemId", "e1"}},
                                     {{"Id", "song-0102"}, {"PlaylistItemId", "e2"}},
                                     {{"Id", "song-0103"}, {"PlaylistItemId", "e3"}},
                                     {{"Id", "song-0104"}, {"PlaylistItemId", "e4"}}}}};
}

Json sessionsWith(const std::string& selfDeviceId) {
    Json list = Json::array({pcSession()});
    // This app itself: left out.
    list.push_back(Json{{"Id", "sess-me"}, {"UserId", fstest::FakeJellyfin::kUserId}, {"Client", "Finstack"},
                        {"DeviceName", "Test phone"}, {"DeviceId", selfDeviceId}, {"SupportsRemoteControl", true}});
    // Someone else's: left out.
    list.push_back(Json{{"Id", "sess-other"}, {"UserId", "someone-else"}, {"Client", "Jellyfin Web"},
                        {"DeviceName", "Firefox"}, {"DeviceId", "dev-ff"}, {"SupportsRemoteControl", true},
                        {"NowPlayingItem", {{"Id", "song-0201"}, {"Name", "Song 02-01"}, {"Type", "Audio"}}}});
    // An app that plays nothing and takes no commands: left out.
    list.push_back(Json{{"Id", "sess-idle"}, {"UserId", fstest::FakeJellyfin::kUserId}, {"Client", "Sonicwave"},
                        {"DeviceName", "Pixel 9"}, {"DeviceId", "dev-sw-idle"}, {"SupportsRemoteControl", false}});
    // Sonicwave playing: listed, but it can't be controlled.
    list.push_back(Json{{"Id", "sess-sw"}, {"UserId", fstest::FakeJellyfin::kUserId}, {"Client", "Sonicwave"},
                        {"DeviceName", "Galaxy S25"}, {"DeviceId", "dev-sw"}, {"SupportsRemoteControl", false},
                        {"PlayState", {{"PositionTicks", 10000000}, {"IsPaused", true}}},
                        {"NowPlayingItem", {{"Id", "song-0301"}, {"Name", "Song 03-01"}, {"Type", "Audio"},
                                            {"MediaType", "Audio"}, {"RunTimeTicks", 2400000000LL}}}});
    // A TV doing nothing, ready to be sent something.
    list.push_back(Json{{"Id", "sess-tv"}, {"UserId", fstest::FakeJellyfin::kUserId}, {"Client", "Jellyfin Android TV"},
                        {"DeviceName", "Living room"}, {"DeviceId", "dev-tv"}, {"SupportsRemoteControl", true},
                        {"PlayableMediaTypes", {"Audio", "Video"}}});
    return list;
}

struct ConnectFixture {
    fstest::FakeJellyfin server;
    std::unique_ptr<Core> core;
    std::string accountId;
    std::string deviceId;
    std::mutex eventsMutex;
    std::vector<std::pair<std::string, Json>> events;

    ConnectFixture() {
        CoreConfig c;
        c.dataDir = ":memory:";
        c.platform = "android";
        c.deviceName = "Test phone";
        c.audioOutput = "null";
        c.retryDelayMs = 1;
        core = std::make_unique<Core>(c);
        core->setHttp(std::make_unique<fstest::Forward>(server));
        core->setEventSink([this](const std::string& type, const std::string& json) {
            std::lock_guard<std::mutex> g(eventsMutex);
            events.emplace_back(type, Json::parse(json));
        });
        Json found = ok("server.discover", {{"address", "192.168.1.20"}});
        accountId = ok("auth.signIn", {{"server", found}, {"username", "andy"}, {"password", "hunter2"}})["id"];
        deviceId = ok("core.info")["deviceId"];
        std::lock_guard<std::mutex> lock(server.mutex);
        server.sessions = sessionsWith(deviceId);
    }
    ~ConnectFixture() { core.reset(); }

    Json ok(const std::string& method, const Json& params = Json::object()) {
        Json r = core->call(method, params);
        INFO(method << " -> " << r.dump().substr(0, 2000));
        REQUIRE(r["ok"] == true);
        return r["result"];
    }
    Json fail(const std::string& method, const Json& params = Json::object()) {
        Json r = core->call(method, params);
        INFO(method << " -> " << r.dump());
        REQUIRE(r["ok"] == false);
        return r["error"];
    }
    std::vector<std::string> commands() {
        std::lock_guard<std::mutex> lock(server.mutex);
        return server.sessionCommands;
    }
    std::optional<Json> lastEvent(const std::string& type) {
        std::lock_guard<std::mutex> g(eventsMutex);
        for (auto it = events.rbegin(); it != events.rend(); ++it)
            if (it->first == type) return it->second;
        return std::nullopt;
    }
    int countPath(const std::string& path, const std::string& bodyPart = "") {
        std::lock_guard<std::mutex> lock(server.mutex);
        int n = 0;
        for (const auto& r : server.seen) {
            const std::string p = r.url.substr(server.base.size());
            if (p.substr(0, p.find('?')) == path && (bodyPart.empty() || r.body.find(bodyPart) != std::string::npos)) n++;
        }
        return n;
    }
};

const Json* deviceNamed(const Json& list, const std::string& name) {
    for (const auto& d : list["devices"])
        if (d.value("name", std::string()) == name) return &d;
    return nullptr;
}

} // namespace

TEST_CASE("connect: the other devices, with what they're playing, this one first") {
    ConnectFixture f;
    Json list = f.ok("connect.devices", {{"refresh", true}});
    INFO(list.dump(2));
    REQUIRE(list["devices"].size() == 4);  // this phone, the PC, Sonicwave, the TV

    const Json& me = list["devices"][0];
    CHECK(me["self"] == true);
    CHECK(me["name"] == "Test phone");
    CHECK(me["kind"] == "phone");

    // Playing first, then paused, then idle.
    CHECK(list["devices"][1]["name"] == "Andy's PC");
    CHECK(list["devices"][2]["name"] == "Galaxy S25");
    CHECK(list["devices"][3]["name"] == "Living room");

    const Json* pc = deviceNamed(list, "Andy's PC");
    REQUIRE(pc);
    CHECK((*pc)["id"] == "sess-pc");
    CHECK((*pc)["accountId"] == f.accountId);
    CHECK((*pc)["client"] == "Finstack");
    CHECK((*pc)["kind"] == "computer");
    CHECK((*pc)["canControl"] == true);
    CHECK((*pc)["canPlay"] == true);
    CHECK((*pc)["playing"] == true);
    CHECK((*pc)["item"]["id"] == "song-0103");
    CHECK((*pc)["item"]["name"] == "Song 01-03");
    CHECK((*pc)["item"]["images"]["primary"].get<std::string>().find("/Items/album-01/Images/Primary") != std::string::npos);
    CHECK((*pc)["durationMs"] == 30000);
    CHECK((*pc)["queueCount"] == 4);
    CHECK((*pc)["queueIndex"] == 2);
    CHECK((*pc)["repeat"] == "all");
    CHECK((*pc)["volume"] == 80);
    // Two seconds at its last report, four seconds ago, playing since: about six seconds now.
    const int64_t at = (*pc)["positionMs"];
    CHECK(at >= 5000);
    CHECK(at <= 9000);

    const Json* sw = deviceNamed(list, "Galaxy S25");
    REQUIRE(sw);
    CHECK((*sw)["canControl"] == false);
    CHECK((*sw)["playing"] == false);
    CHECK((*sw)["paused"] == true);
    CHECK((*sw)["positionMs"] == 1000);  // paused: where it stopped
    CHECK((*sw)["kind"] == "phone");

    const Json* tv = deviceNamed(list, "Living room");
    REQUIRE(tv);
    CHECK((*tv)["kind"] == "tv");
    CHECK((*tv)["item"].is_null());
    CHECK((*tv)["canPlay"] == true);

    // An event says when they change.
    REQUIRE(f.lastEvent("connect.devices"));
    CHECK(f.lastEvent("connect.devices")->at("devices").size() == 4);
}

TEST_CASE("connect: other devices are controlled through the server") {
    ConnectFixture f;
    f.ok("connect.devices", {{"refresh", true}});
    f.ok("connect.control", {{"accountId", f.accountId}, {"sessionId", "sess-pc"}, {"command", "pause"}});
    f.ok("connect.control", {{"accountId", f.accountId}, {"sessionId", "sess-pc"}, {"command", "next"}});
    f.ok("connect.control", {{"accountId", f.accountId}, {"sessionId", "sess-pc"}, {"command", "seek"}, {"positionMs", 61500}});
    const auto sent = f.commands();
    REQUIRE(sent.size() == 3);
    CHECK(sent[0] == "/Sessions/sess-pc/Playing/Pause");
    CHECK(sent[1] == "/Sessions/sess-pc/Playing/NextTrack");
    CHECK(sent[2] == "/Sessions/sess-pc/Playing/Seek?seekPositionTicks=615000000");
    CHECK(f.fail("connect.control", {{"accountId", f.accountId}, {"sessionId", "sess-pc"}, {"command", "dance"}})["code"] ==
          "invalid_argument");

    // Paused shows at once, before the PC tells the server, at the spot it was sent to.
    Json list = f.ok("connect.devices");
    const Json* pc = deviceNamed(list, "Andy's PC");
    REQUIRE(pc);
    CHECK((*pc)["paused"] == true);
    CHECK((*pc)["positionMs"] == 30000);  // the seek, held at the song's end (30 s)
}

TEST_CASE("connect: the devices sheet keeps the list fresh while it shows") {
    ConnectFixture f;
    f.ok("connect.watch", {{"on", true}, {"fast", true}});
    REQUIRE(waitUntil([&] { return f.lastEvent("connect.devices").has_value(); }, 3000));
    {
        std::lock_guard<std::mutex> lock(f.server.mutex);
        f.server.sessions[0]["PlayState"]["IsPaused"] = true;
    }
    // Asked again a few seconds later, and the change comes as an event.
    REQUIRE(waitUntil([&] {
        auto e = f.lastEvent("connect.devices");
        const Json* pc = e ? deviceNamed(*e, "Andy's PC") : nullptr;
        return pc && (*pc)["paused"] == true;
    }, 8000));
    f.ok("connect.watch", {{"on", false}});
    const int asked = f.countPath("/Sessions");
    std::this_thread::sleep_for(std::chrono::milliseconds(4500));
    CHECK(f.countPath("/Sessions") == asked);  // not asked while nothing shows the devices
}

#if defined(SONICA_HAS_FFMPEG) && defined(SONICA_HAS_OUTPUT)

namespace {

// The same long WAV for every song.
struct WavFiles : StreamTransport {
    std::string wav;
    explicit WavFiles(double seconds) {
        const int rate = 44100, frames = static_cast<int>(seconds * rate);
        auto put32 = [&](uint32_t v) { wav.append(reinterpret_cast<const char*>(&v), 4); };
        auto put16 = [&](uint16_t v) { wav.append(reinterpret_cast<const char*>(&v), 2); };
        wav += "RIFF";
        put32(36 + frames * 4);
        wav += "WAVEfmt ";
        put32(16);
        put16(1);
        put16(2);
        put32(rate);
        put32(rate * 4);
        put16(4);
        put16(16);
        wav += "data";
        put32(frames * 4);
        for (int i = 0; i < frames; i++) {
            const auto v = static_cast<uint16_t>(static_cast<int16_t>(6000 * std::sin(i * 0.05)));
            put16(v);
            put16(v);
        }
    }
    struct Source : ByteSource {
        const std::string& data;
        size_t at;
        Source(const std::string& d, size_t a) : data(d), at(a) {}
        long long read(void* buf, size_t n) override {
            const size_t take = std::min(n, data.size() - at);
            std::memcpy(buf, data.data() + at, take);
            at += take;
            return static_cast<long long>(take);
        }
    };
    StreamOpen open(const std::string& url, const Headers&, long long offset, int) override {
        StreamOpen o;
        if (url.find("/Audio/song-") == std::string::npos) {
            o.status = 404;
            return o;
        }
        const long long size = static_cast<long long>(wav.size());
        o.status = offset > 0 ? 206 : 200;
        if (offset > 0)
            o.headers = {{"Content-Range", "bytes " + std::to_string(offset) + "-" + std::to_string(size - 1) + "/" +
                                               std::to_string(size)}};
        else
            o.headers = {{"Content-Length", std::to_string(size)}};
        o.source = std::make_unique<Source>(wav, static_cast<size_t>(offset));
        return o;
    }
};

// A pretend server socket: the test says what the server sends; what the app sends is kept.
struct FakeSockets : SocketTransport {
    struct Conn : Socket {
        FakeSockets* owner = nullptr;
        SocketHandler handler;
        bool open = false;
        bool send(const std::string& text) override {
            std::lock_guard<std::mutex> lock(owner->mutex);
            owner->sent.push_back(text);
            return open;
        }
        ~Conn() override {
            std::lock_guard<std::mutex> lock(owner->mutex);
            if (owner->live == this) owner->live = nullptr;
        }
    };
    std::mutex mutex;
    std::vector<std::string> urls;
    Headers headers;
    std::vector<std::string> sent;
    Conn* live = nullptr;

    std::unique_ptr<Socket> open(const std::string& url, const Headers& h, SocketHandler handler) override {
        std::lock_guard<std::mutex> lock(mutex);
        urls.push_back(url);
        headers = h;
        auto c = std::make_unique<Conn>();
        c->owner = this;
        c->handler = std::move(handler);
        live = c.get();
        return c;
    }
    int opened() {
        std::lock_guard<std::mutex> lock(mutex);
        return static_cast<int>(urls.size());
    }
    bool hasLive() {
        std::lock_guard<std::mutex> lock(mutex);
        return live != nullptr;
    }
    void event(SocketEvent e, const std::string& text = "") {
        std::lock_guard<std::mutex> lock(mutex);
        if (!live) return;
        if (e == SocketEvent::Open) live->open = true;
        live->handler(e, text);
    }
    void say(const Json& message) { event(SocketEvent::Text, message.dump()); }
    bool wasSent(const std::string& part) {
        std::lock_guard<std::mutex> lock(mutex);
        for (const auto& s : sent)
            if (s.find(part) != std::string::npos) return true;
        return false;
    }
};

} // namespace

TEST_CASE("connect: what plays on the PC is taken over here, from the same spot with the same queue") {
    ConnectFixture f;
    f.server.songTicks = 300000000;  // 30 s songs
    f.core->setStreams(std::make_unique<WavFiles>(30.0));
    f.ok("music.sync", {{"accountId", f.accountId}});
    Json state = f.ok("connect.playHere", {{"accountId", f.accountId}, {"sessionId", "sess-pc"}});
    INFO(state.dump());
    CHECK(state["song"]["id"] == "song-0103");
    CHECK(state["count"] == 4);
    CHECK(state["index"] == 2);
    CHECK(state["repeat"] == "all");
    CHECK(state["stoppedThere"] == true);
    CHECK(state["device"] == "Andy's PC");
    REQUIRE(waitUntil([&] { return f.ok("music.state")["playing"] == true; }, 5000));
    CHECK(f.ok("music.state")["positionMs"].get<int64_t>() >= 5000);
    // And it stops there.
    const auto sent = f.commands();
    REQUIRE(!sent.empty());
    CHECK(sent.back() == "/Sessions/sess-pc/Playing/Stop");

    // The server hears the queue with the song, so the PC (or anything else) can carry it on.
    REQUIRE(waitUntil([&] { return f.countPath("/Sessions/Playing", "\"NowPlayingQueue\"") >= 1; }, 5000));
    CHECK(f.countPath("/Sessions/Playing", "\"PlaylistItemId\"") >= 1);
    CHECK(f.countPath("/Sessions/Playing", "\"RepeatMode\":\"RepeatAll\"") >= 1);

    // Nothing playing there: says so.
    {
        std::lock_guard<std::mutex> lock(f.server.mutex);
        f.server.sessions[0].erase("NowPlayingItem");
    }
    CHECK(f.fail("connect.playHere", {{"accountId", f.accountId}, {"sessionId", "sess-pc"}})["code"] == "not_found");
    // Sonicwave can be taken over but not stopped from here.
    state = f.ok("connect.playHere", {{"accountId", f.accountId}, {"sessionId", "sess-sw"}});
    CHECK(state["song"]["id"] == "song-0301");
    CHECK(state["stoppedThere"] == false);
    f.ok("music.stop");
}

TEST_CASE("connect: what plays here is sent to the TV and paused here") {
    ConnectFixture f;
    f.server.songTicks = 300000000;
    f.core->setStreams(std::make_unique<WavFiles>(30.0));
    f.ok("music.sync", {{"accountId", f.accountId}});
    f.ok("music.play", {{"accountId", f.accountId}, {"albumId", "album-02"}, {"startId", "song-0203"}, {"startMs", 4000}});
    REQUIRE(waitUntil([&] { return f.ok("music.state")["playing"] == true; }, 5000));
    CHECK(f.ok("music.state")["positionMs"].get<int64_t>() >= 4000);
    Json r = f.ok("connect.playThere", {{"accountId", f.accountId}, {"sessionId", "sess-tv"}});
    CHECK(r["sent"] == 21);
    CHECK(r["device"] == "Living room");
    const auto sent = f.commands();
    REQUIRE(sent.size() == 1);
    INFO(sent[0]);
    CHECK(sent[0].find("/Sessions/sess-tv/Playing?playCommand=PlayNow&itemIds=song-0201%2Csong-0202%2Csong-0203") == 0);
    CHECK(sent[0].find("&startIndex=2&startPositionTicks=") != std::string::npos);
    CHECK(f.ok("music.state")["playing"] == false);
    // Sonicwave takes no commands.
    CHECK(f.fail("connect.playThere", {{"accountId", f.accountId}, {"sessionId", "sess-sw"}})["code"] == "unsupported");
}

TEST_CASE("connect: other devices control this one through the server's socket") {
    ConnectFixture f;
    f.server.songTicks = 300000000;
    f.core->setStreams(std::make_unique<WavFiles>(30.0));
    auto* sockets = new FakeSockets;
    f.core->setSockets(std::unique_ptr<SocketTransport>(sockets));
    f.ok("music.sync", {{"accountId", f.accountId}});

    f.ok("connect.listen", {{"on", true}});
    REQUIRE(waitUntil([&] { return sockets->opened() == 1; }, 3000));
    CHECK(f.countPath("/Sessions/Capabilities/Full") == 1);
    {
        std::lock_guard<std::mutex> lock(sockets->mutex);
        CHECK(sockets->urls[0] == std::string("ws://192.168.1.20:8096/socket?api_key=") + fstest::FakeJellyfin::kToken +
                                      "&deviceId=" + f.deviceId);
        bool signed_ = false;
        for (const auto& [k, v] : sockets->headers) signed_ = signed_ || (k == "Authorization" && v.find("Token=") != std::string::npos);
        CHECK(signed_);
    }
    sockets->event(SocketEvent::Open);
    sockets->say({{"MessageType", "ForceKeepAlive"}, {"Data", 60}});
    REQUIRE(waitUntil([&] { return sockets->wasSent("\"KeepAlive\""); }, 3000));

    f.ok("music.play", {{"accountId", f.accountId}, {"ids", {"song-0101", "song-0102", "song-0103"}}});
    REQUIRE(waitUntil([&] { return f.ok("music.state")["playing"] == true; }, 5000));

    sockets->say({{"MessageType", "Playstate"}, {"Data", {{"Command", "Pause"}}}});
    REQUIRE(waitUntil([&] { return f.ok("music.state")["playing"] == false; }, 3000));
    sockets->say({{"MessageType", "Playstate"}, {"Data", {{"Command", "Unpause"}}}});
    REQUIRE(waitUntil([&] { return f.ok("music.state")["playing"] == true; }, 3000));
    sockets->say({{"MessageType", "Playstate"}, {"Data", {{"Command", "Seek"}, {"SeekPositionTicks", 120000000}}}});
    REQUIRE(waitUntil([&] { return f.ok("music.state")["positionMs"].get<int64_t>() >= 12000; }, 3000));
    sockets->say({{"MessageType", "Playstate"}, {"Data", {{"Command", "NextTrack"}}}});
    REQUIRE(waitUntil([&] { return f.ok("music.state")["song"]["id"] == "song-0102"; }, 3000));
    sockets->say({{"MessageType", "GeneralCommand"}, {"Data", {{"Name", "SetRepeatMode"}, {"Arguments", {{"RepeatMode", "RepeatOne"}}}}}});
    REQUIRE(waitUntil([&] { return f.ok("music.state")["repeat"] == "one"; }, 3000));
    sockets->say({{"MessageType", "GeneralCommand"}, {"Data", {{"Name", "SetVolume"}, {"Arguments", {{"Volume", "40"}}}}}});
    REQUIRE(waitUntil([&] { return std::abs(f.ok("music.state")["volume"].get<double>() - 0.4) < 0.01; }, 3000));

    // Play these, from the second, two seconds in.
    sockets->say({{"MessageType", "Play"},
                  {"Data", {{"ItemIds", {"song-0201", "song-0202"}}, {"StartIndex", 1}, {"StartPositionTicks", 20000000},
                            {"PlayCommand", "PlayNow"}}}});
    REQUIRE(waitUntil([&] { Json s = f.ok("music.state"); return s["song"]["id"] == "song-0202" && s["count"] == 2; }, 3000));
    REQUIRE(waitUntil([&] { return f.ok("music.state")["positionMs"].get<int64_t>() >= 2000; }, 3000));
    sockets->say({{"MessageType", "Play"}, {"Data", {{"ItemIds", {"song-0301"}}, {"PlayCommand", "PlayNext"}}}});
    REQUIRE(waitUntil([&] { return f.ok("music.state")["count"] == 3; }, 3000));
    CHECK(f.ok("music.queue")["entries"][2]["song"]["id"] == "song-0301");

    // The live list of devices while a screen shows them.
    f.ok("connect.watch", {{"on", true}});
    REQUIRE(waitUntil([&] { return sockets->wasSent("\"SessionsStart\""); }, 3000));
    Json changed = pcSession();
    changed["DeviceName"] = "Andy's PC (live)";
    sockets->say({{"MessageType", "Sessions"}, {"Data", Json::array({changed})}});
    REQUIRE(waitUntil([&] {
        auto e = f.lastEvent("connect.devices");
        return e && deviceNamed(*e, "Andy's PC (live)") != nullptr;
    }, 3000));
    f.ok("connect.watch", {{"on", false}});
    REQUIRE(waitUntil([&] { return sockets->wasSent("\"SessionsStop\""); }, 3000));

    // Stopped from elsewhere: stops here, keeping the queue.
    sockets->say({{"MessageType", "Playstate"}, {"Data", {{"Command", "Stop"}}}});
    REQUIRE(waitUntil([&] { return f.ok("music.state")["playing"] == false; }, 3000));
    CHECK(f.ok("music.state")["song"]["id"] == "song-0202");

    // The connection drops: it's opened again (and the server told again what this app can do).
    sockets->event(SocketEvent::Closed, "gone");
    REQUIRE(waitUntil([&] { return sockets->opened() == 2; }, 6000));
    CHECK(f.countPath("/Sessions/Capabilities/Full") == 2);
    CHECK(f.ok("connect.status")["sockets"][0]["connecting"] == true);

    // Signed out: the socket closes straight away.
    f.ok("accounts.remove", {{"accountId", f.accountId}});
    REQUIRE(waitUntil([&] { return !sockets->hasLive(); }, 3000));
}

TEST_CASE("connect: a server that drops the socket when asked for its live list isn't asked again") {
    ConnectFixture f;
    auto* sockets = new FakeSockets;
    f.core->setSockets(std::unique_ptr<SocketTransport>(sockets));
    f.ok("connect.listen", {{"on", true}});
    f.ok("connect.watch", {{"on", true}});
    REQUIRE(waitUntil([&] { return sockets->opened() == 1; }, 3000));
    sockets->event(SocketEvent::Open);
    REQUIRE(waitUntil([&] { return sockets->wasSent("\"SessionsStart\""); }, 3000));
    sockets->event(SocketEvent::Closed, "not allowed");
    REQUIRE(waitUntil([&] { return sockets->opened() == 2; }, 6000));
    {
        std::lock_guard<std::mutex> lock(sockets->mutex);
        sockets->sent.clear();
    }
    sockets->event(SocketEvent::Open);
    sockets->say({{"MessageType", "ForceKeepAlive"}, {"Data", 60}});
    REQUIRE(waitUntil([&] { return sockets->wasSent("\"KeepAlive\""); }, 3000));
    CHECK_FALSE(sockets->wasSent("\"SessionsStart\""));
    // The list is still asked for now and then.
    const int asked = f.countPath("/Sessions");
    REQUIRE(waitUntil([&] { return f.countPath("/Sessions") > asked; }, 15000));
}

#endif
