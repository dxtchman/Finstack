// Video: choosing tracks from the settings, and on builds with libmpv, playing a real (tiny) file through the
// command bus with no screen or sound card: the server's track numbers matched to the file's, external subtitles
// read like the video, intros skipped, the next episode found, converted streams asked for again, and every step
// reported to the server.
#include <doctest.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <thread>

#include "fake_server.hpp"
#include "firefin/core.hpp"
#include "firefin/video.hpp"

using namespace firefin;

namespace {

MediaStream stream(MediaStream::Kind kind, int index, const std::string& language, bool isDefault = false,
                   bool forced = false) {
    MediaStream s;
    s.kind = kind;
    s.index = index;
    s.language = language;
    s.isDefault = isDefault;
    s.isForced = forced;
    return s;
}

MediaSource sampleSource() {
    using K = MediaStream::Kind;
    MediaSource src;
    src.defaultAudioIndex = 1;
    src.defaultSubtitleIndex = -1;
    src.streams = {stream(K::Video, 0, ""),          stream(K::Audio, 1, "eng", true),
                   stream(K::Audio, 2, "jpn"),       stream(K::Subtitle, 3, "eng"),
                   stream(K::Subtitle, 4, "eng", false, true), stream(K::Subtitle, 5, "jpn")};
    return src;
}

} // namespace

TEST_CASE("the tracks to start with follow the settings") {
    const MediaSource src = sampleSource();
    VideoSettings s;

    TrackChoice c = chooseTracks(src, s, -1, -1);
    CHECK(c.audio == 1);
    CHECK(c.subtitle == -1);  // the server chose none

    s.audioLanguage = "JPN";
    s.subtitleMode = "always";
    c = chooseTracks(src, s, -1, -1);
    CHECK(c.audio == 2);
    CHECK(c.subtitle == 5);  // the audio's language

    s.subtitleLanguage = "eng";
    c = chooseTracks(src, s, -1, -1);
    CHECK(c.subtitle == 3);  // full subtitles before forced ones

    s = VideoSettings{};
    s.subtitleMode = "forced";
    CHECK(chooseTracks(src, s, -1, -1).subtitle == 4);
    s.subtitleMode = "off";
    CHECK(chooseTracks(src, s, -1, -1).subtitle == -1);

    // Asked for wins; asked for but not there falls back.
    c = chooseTracks(src, s, 2, -2);
    CHECK(c.audio == 2);
    CHECK(c.subtitle == -1);
    c = chooseTracks(src, VideoSettings{}, 9, 5);
    CHECK(c.audio == 1);
    CHECK(c.subtitle == 5);

    MediaSource withDefault = src;
    withDefault.defaultSubtitleIndex = 3;
    CHECK(chooseTracks(withDefault, VideoSettings{}, -1, -1).subtitle == 3);
}

TEST_CASE("playback settings stay within bounds") {
    VideoSettings s = VideoSettings::fromJson(Json{{"maxBitrate", -5},
                                                   {"subtitleMode", "sometimes"},
                                                   {"subtitleScale", 9},
                                                   {"skipIntro", "maybe"},
                                                   {"autoplayNext", false}});
    CHECK(s.maxBitrate == 0);
    CHECK(s.subtitleMode == "default");
    CHECK(s.subtitleScale == doctest::Approx(3.0));
    CHECK(s.skipIntro == "ask");
    CHECK_FALSE(s.autoplayNext);
    CHECK(VideoSettings::fromJson(s.toJson()).toJson() == s.toJson());

    CoreConfig c;
    c.dataDir = ":memory:";
    c.platform = "test";
    Core core(c);
    Json r = core.call("video.settings.set", {{"skipIntro", "auto"}});
    REQUIRE(r["ok"] == true);
    r = core.call("video.settings.set", {{"subtitleScale", 1.5}});
    CHECK(r["result"]["skipIntro"] == "auto");  // kept: only what's given changes
    CHECK(core.call("video.settings.get", Json::object())["result"]["subtitleScale"] == 1.5);
}

#ifdef FIREFIN_HAS_MPV

namespace {

// Serves the clip for the server's stream addresses (direct and converted) and the French subtitles.
struct ClipStreams : StreamTransport {
    std::string clip = fftest::fixture("video/clip.mkv");
    std::string subtitles = fftest::fixture("video/clip.fre.srt");
    std::atomic<int> videoOpens{0};
    std::atomic<int> subtitleOpens{0};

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

    StreamOpen open(const std::string& url, const Headers& headers, long long offset, int) override {
        StreamOpen o;
        bool auth = false;
        for (const auto& [k, v] : headers) auth = auth || (k == "Authorization" && v.find("Token=") != std::string::npos);
        const std::string* data = nullptr;
        if (url.find("/Subtitles/4/0/Stream.srt") != std::string::npos) {
            data = &subtitles;
            ++subtitleOpens;
        } else if (url.find("/Videos/clip-") != std::string::npos || url.find("/videos/clip-") != std::string::npos) {
            data = &clip;
            ++videoOpens;
        }
        if (!data || !auth || data->empty()) {
            o.status = 404;
            return o;
        }
        const long long size = static_cast<long long>(data->size());
        if (offset > size) {
            o.status = 416;
            return o;
        }
        o.status = offset > 0 ? 206 : 200;
        if (offset > 0)
            o.headers = {{"Content-Range", "bytes " + std::to_string(offset) + "-" + std::to_string(size - 1) + "/" +
                                               std::to_string(size)}};
        else
            o.headers = {{"Content-Length", std::to_string(size)}};
        o.source = std::make_unique<Source>(*data, static_cast<size_t>(offset));
        return o;
    }
};

template <class Fn>
bool waitFor(Fn&& fn, int ms) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < end) {
        if (fn()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return fn();
}

struct VideoFixture {
    fftest::FakeJellyfin server;
    std::unique_ptr<Core> core;
    ClipStreams* streams = nullptr;
    std::string accountId;
    std::mutex eventsMutex;
    std::vector<std::pair<std::string, Json>> events;

    VideoFixture() {
        CoreConfig c;
        c.dataDir = ":memory:";
        c.platform = "test";
        c.deviceName = "Test phone";
        c.audioOutput = "null";
        c.videoOutput = "null";
        core = std::make_unique<Core>(c);
        core->setHttp(std::make_unique<fftest::Forward>(server));
        auto s = std::make_unique<ClipStreams>();
        streams = s.get();
        core->setStreams(std::move(s));
        core->setEventSink([this](const std::string& type, const std::string& json) {
            std::lock_guard<std::mutex> g(eventsMutex);
            events.emplace_back(type, Json::parse(json));
        });
        Json found = ok("server.discover", {{"address", "192.168.1.20"}});
        accountId = ok("auth.signIn", {{"server", found}, {"username", "andy"}, {"password", "hunter2"}})["id"];
    }

    // The core goes first: its players' threads send events here until it's gone.
    ~VideoFixture() { core.reset(); }

    Json ok(const std::string& method, const Json& params = Json::object()) {
        Json r = core->call(method, params);
        INFO(method << " -> " << r.dump().substr(0, 3000));
        REQUIRE(r["ok"] == true);
        return r["result"];
    }
    Json fail(const std::string& method, const Json& params = Json::object()) {
        Json r = core->call(method, params);
        INFO(method << " -> " << r.dump().substr(0, 3000));
        REQUIRE(r["ok"] == false);
        return r["error"];
    }
    Json open(const std::string& itemId, Json extra = Json::object()) {
        extra["accountId"] = accountId;
        extra["itemId"] = itemId;
        return ok("video.open", extra);
    }
    Json state() { return ok("video.state"); }
    bool until(const std::function<bool(const Json&)>& fn, int ms = 6000) {
        return waitFor([&] { return fn(state()); }, ms);
    }
    int64_t position() { return state()["positionMs"].get<int64_t>(); }
    // Requests to the server whose address starts with path and whose body holds every part.
    int sent(const std::string& path, std::initializer_list<std::string> parts = {}) {
        std::lock_guard<std::mutex> lock(server.mutex);
        int n = 0;
        for (const auto& r : server.seen) {
            const std::string p = r.url.substr(server.base.size());
            if (p.rfind(path, 0) != 0) continue;
            bool all = true;
            for (const auto& part : parts) all = all && r.body.find(part) != std::string::npos;
            if (all) n++;
        }
        return n;
    }
    int eventCount(const std::string& type) {
        std::lock_guard<std::mutex> g(eventsMutex);
        int n = 0;
        for (const auto& e : events) n += e.first == type ? 1 : 0;
        return n;
    }
};

bool near(int64_t a, int64_t b, int64_t within) { return a >= b - within && a <= b + within; }

} // namespace

TEST_CASE("a film plays, pauses and seeks, and the server hears about it") {
    VideoFixture f;
    Json st = f.open("clip-1");
    CHECK(st["active"] == true);
    CHECK(st["method"] == "DirectPlay");
    CHECK(st["durationMs"] == 4128);
    CHECK(st["audio"].size() == 2);
    CHECK(st["subtitles"].size() == 2);
    CHECK(st["chapters"].size() == 2);
    CHECK(st["audioIndex"] == 1);
    CHECK(st["subtitleIndex"] == -1);

    REQUIRE(f.until([](const Json& s) { return s["playing"] == true && s["positionMs"].get<int64_t>() > 300; }));
    CHECK(f.state()["info"]["aid"] == "1");
    CHECK(f.state()["info"]["sid"] == "no");
    CHECK(f.state()["width"] == 64);
    CHECK(waitFor([&] { return f.sent("/Sessions/Playing", {"\"ItemId\":\"clip-1\"", "\"PlayMethod\":\"DirectPlay\""}) >= 1; }, 2000));
    CHECK(f.eventCount("video.state") >= 1);

    f.ok("video.pause");
    REQUIRE(f.until([](const Json& s) { return s["paused"] == true && s["playing"] == false; }));
    CHECK(waitFor([&] { return f.sent("/Sessions/Playing/Progress", {"\"EventName\":\"Pause\""}) == 1; }, 2000));

    f.ok("video.seek", {{"positionMs", 2000}});
    REQUIRE(f.until([](const Json& s) { return near(s["positionMs"].get<int64_t>(), 2000, 150) && s["buffering"] == false; }));
    CHECK(waitFor([&] { return f.sent("/Sessions/Playing/Progress", {"\"EventName\":\"TimeUpdate\""}) >= 1; }, 2000));
    f.ok("video.seek", {{"offsetMs", -1000}});
    REQUIRE(f.until([](const Json& s) { return near(s["positionMs"].get<int64_t>(), 1000, 150); }));

    f.ok("video.resume");
    CHECK(waitFor([&] { return f.sent("/Sessions/Playing/Progress", {"\"EventName\":\"Unpause\""}) == 1; }, 2000));
    REQUIRE(f.until([](const Json& s) { return s["positionMs"].get<int64_t>() > 1200; }));

    st = f.ok("video.stop");
    CHECK(st["active"] == false);
    CHECK(waitFor([&] { return f.sent("/Sessions/Playing/Stopped", {"\"ItemId\":\"clip-1\""}) == 1; }, 2000));
}

TEST_CASE("the server's track numbers are matched to the file's tracks") {
    VideoFixture f;
    f.open("clip-1", {{"audioIndex", 2}, {"subtitleIndex", 3}});
    // Chosen before anything was decoded.
    REQUIRE(f.until([](const Json& s) { return s["playing"] == true; }));
    // mpv tells of the chosen tracks a moment after the file has loaded, so they're waited for.
    CHECK(f.until([](const Json& s) { return s["info"]["aid"] == "2" && s["info"]["sid"] == "1"; }));

    f.ok("video.setAudio", {{"index", 1}});
    CHECK(f.until([](const Json& s) { return s["info"]["aid"] == "1" && s["audioIndex"] == 1; }));

    // French: a file of its own, read through the app's HTTP like the video.
    f.ok("video.setSubtitle", {{"index", 4}});
    CHECK(f.until([](const Json& s) { return s["info"]["sid"] == "2" && s["subtitleIndex"] == 4; }));
    CHECK(f.streams->subtitleOpens >= 1);

    f.ok("video.setSubtitle", {{"index", 3}});
    CHECK(f.until([](const Json& s) { return s["info"]["sid"] == "1"; }));
    f.ok("video.setSubtitle", {{"index", -1}});
    CHECK(f.until([](const Json& s) { return s["info"]["sid"] == "no" && s["subtitleIndex"] == -1; }));

    CHECK(f.fail("video.setAudio", {{"index", 9}})["code"] == "not_found");
    CHECK(f.fail("video.setSubtitle", {{"index", 1}})["code"] == "not_found");  // audio, not subtitles
}

TEST_CASE("a film played to the end counts as watched") {
    VideoFixture f;
    f.open("clip-1", {{"startMs", 3300}});
    REQUIRE(f.until([](const Json& s) { return s["ended"] == true; }));
    CHECK(f.state()["playing"] == false);
    CHECK(waitFor([&] { return f.sent("/Sessions/Playing/Stopped", {"\"PositionTicks\":41280000"}) == 1; }, 2000));
    // The first report said where it started.
    CHECK(f.sent("/Sessions/Playing", {"\"PositionTicks\":33000000"}) >= 1);

    // Play again from the end: back to the start.
    f.ok("video.resume");
    REQUIRE(f.until([](const Json& s) { return s["ended"] == false && s["playing"] == true; }));
    CHECK(f.position() < 2000);
}

TEST_CASE("intros can be skipped, or skip themselves") {
    VideoFixture f;
    // Asked: the intro (1 s to 2.5 s) shows in the state while it plays.
    f.open("clip-1", {{"startMs", 1200}});
    REQUIRE(f.until([](const Json& s) { return s["playing"] == true && !s["segment"].is_null(); }));
    CHECK(f.state()["segment"]["type"] == "Intro");
    CHECK(f.state()["segment"]["endMs"] == 2500);
    f.ok("video.skipSegment");
    REQUIRE(f.until([](const Json& s) { return s["positionMs"].get<int64_t>() >= 2490 && s["segment"].is_null(); }, 3000));
    CHECK(f.fail("video.skipSegment")["code"] == "not_found");

    // Automatic.
    f.ok("video.settings.set", {{"skipIntro", "auto"}});
    f.open("clip-1", {{"startMs", 800}});
    REQUIRE(f.until([](const Json& s) { return s["playing"] == true; }));
    const auto t0 = std::chrono::steady_clock::now();
    REQUIRE(f.until([](const Json& s) { return s["positionMs"].get<int64_t>() >= 2490; }, 4000));
    // Far sooner than playing through 1.7 s of intro.
    CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(1300));
}

TEST_CASE("the next episode is found, and keeps the languages chosen") {
    VideoFixture f;
    f.open("clip-ep1");
    REQUIRE(f.until([](const Json& s) { return s["next"].is_object() && s["playing"] == true; }));
    CHECK(f.state()["next"]["id"] == "clip-ep2");  // the special in between is left out

    f.ok("video.setAudio", {{"index", 2}});
    f.ok("video.setSubtitle", {{"index", 4}});
    Json st = f.ok("video.playNext");
    CHECK(st["itemId"] == "clip-ep2");
    CHECK(st["audioIndex"] == 2);
    CHECK(st["subtitleIndex"] == 4);
    REQUIRE(f.until([](const Json& s) { return s["playing"] == true; }));
    CHECK(f.state()["info"]["aid"] == "2");
    CHECK(waitFor([&] { return f.sent("/Sessions/Playing/Stopped", {"\"ItemId\":\"clip-ep1\""}) == 1; }, 2000));

    // The last one has none.
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    CHECK(f.state()["next"].is_null());
    CHECK(f.fail("video.playNext")["code"] == "not_found");
}

TEST_CASE("a converted stream is asked for again to seek or change audio") {
    VideoFixture f;
    f.server.transcode = true;
    Json st = f.open("clip-1");
    CHECK(st["method"] == "Transcode");
    REQUIRE(f.until([](const Json& s) { return s["playing"] == true; }));
    const int asked = f.sent("/Items/clip-1/PlaybackInfo");

    f.ok("video.seek", {{"positionMs", 2000}});
    CHECK(f.sent("/Items/clip-1/PlaybackInfo", {"\"StartTimeTicks\":20000000"}) == 1);
    REQUIRE(f.until([](const Json& s) { return s["playing"] == true && s["positionMs"].get<int64_t>() >= 2000; }));
    // The old conversion was stopped and the new one started.
    CHECK(waitFor([&] { return f.sent("/Sessions/Playing/Stopped") == 1 && f.sent("/Sessions/Playing", {"\"PositionTicks\":20000000"}) >= 1; }, 2000));

    f.ok("video.setAudio", {{"index", 2}});
    CHECK(f.sent("/Items/clip-1/PlaybackInfo", {"\"AudioStreamIndex\":2"}) == 1);
    CHECK(f.sent("/Items/clip-1/PlaybackInfo") == asked + 2);
    CHECK(f.state()["audioIndex"] == 2);
}

#else

TEST_CASE("builds without libmpv say they can't play video") {
    CoreConfig c;
    c.dataDir = ":memory:";
    c.platform = "test";
    Core core(c);
    Json r = core.call("video.open", {{"accountId", "x"}, {"itemId", "y"}});
    CHECK(r["error"]["code"] == "unsupported");
}

#endif
