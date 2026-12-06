// In-app updates: what GitHub's newest release is, whether it's newer, downloading this platform's file (carrying on,
// starting again, the checksum) and doing it all by itself, against a pretend GitHub.
#include <doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "fake_server.hpp"
#include "firefin/core.hpp"

#include "../../core/src/sha256.hpp"
#include "../../core/src/updates.hpp"

using namespace firefin;

namespace {

std::string bytes(size_t n, unsigned seed = 1) {
    std::string s(n, '\0');
    unsigned x = seed * 2654435761u + 12345u;
    for (size_t i = 0; i < n; ++i) {
        x = x * 1664525u + 1013904223u;
        s[i] = static_cast<char>(x >> 24);
    }
    return s;
}

std::string readFile(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void writeFile(const std::filesystem::path& p, const std::string& data) {
    std::filesystem::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary);
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
}

long long nowSeconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

// A data folder of its own, a pretend GitHub with release 0.1.9 for every platform, and a core that is 0.1.5.
struct Fixture {
    fftest::FakeGitHub hub;
    std::filesystem::path dir;
    std::unique_ptr<Core> core;
    std::mutex eventMutex;
    std::vector<Json> events;  // every app.update event, in order

    explicit Fixture(const std::string& platform = "linux", const std::string& version = "0.1.5", bool open = true) {
        std::random_device rd;
        dir = std::filesystem::temp_directory_path() / ("firefin-update-test-" + std::to_string(rd()) + std::to_string(rd()));
        hub.files["Firefin-0.1.9.apk"] = bytes(300000, 1);
        hub.files["Firefin-x86_64.AppImage"] = bytes(200000, 2);
        hub.files["Firefin-mac.zip"] = bytes(150000, 3);
        sums();
        if (open) start(platform, version);
    }
    ~Fixture() {
        core.reset();
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }

    // checksums.txt as CI writes it (sha256sum's lines).
    void sums() {
        hub.checksums.clear();
        for (const auto& [name, data] : hub.files) hub.checksums += sha256Hex(data) + "  " + name + "\n";
    }

    // Opens (or opens again, as the app starting once more) the core on the same data folder.
    void start(const std::string& platform, const std::string& version, int everySec = 6 * 3600) {
        core.reset();
        CoreConfig c;
        c.dataDir = dir.string();
        c.platform = platform;
        c.deviceName = "Andy's test phone";
        c.clientVersion = version;
        c.retryDelayMs = 1;
        c.updateCheckSec = everySec;
        c.audioOutput = "null";
        c.videoOutput = "null";
        core = std::make_unique<Core>(c);
        core->setHttp(std::make_unique<fftest::Forward>(hub));
        core->setStreams(hub.streams());
        core->setEventSink([this](const std::string& type, const std::string& json) {
            if (type != "app.update") return;
            std::lock_guard<std::mutex> lock(eventMutex);
            events.push_back(Json::parse(json));
        });
    }

    Json ok(const std::string& method, const Json& params = Json::object()) {
        Json r = core->call(method, params);
        INFO(method << " -> " << r.dump());
        REQUIRE(r["ok"] == true);
        return r["result"];
    }
    Json fail(const std::string& method, const Json& params = Json::object()) {
        Json r = core->call(method, params);
        INFO(method << " -> " << r.dump());
        REQUIRE(r["ok"] == false);
        return r["error"];
    }
    Json status() { return ok("app.update.status"); }

    // Waits (up to five seconds) for the state the thread should reach.
    Json waitFor(const std::string& state) {
        Json s;
        for (int i = 0; i < 1000; ++i) {
            s = status();
            if (s["state"] == state) return s;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        INFO("still " << s.dump());
        REQUIRE(s["state"] == state);
        return s;
    }
    std::vector<Json> seen() {
        std::lock_guard<std::mutex> lock(eventMutex);
        return events;
    }
    std::filesystem::path downloaded(const std::string& name) const { return dir / "updates" / "0.1.9" / name; }
};

} // namespace

TEST_CASE("SHA-256") {
    CHECK(sha256Hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(sha256Hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(sha256Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    // A million a's, fed in uneven pieces: the same as in one go.
    const std::string million(1000000, 'a');
    CHECK(sha256Hex(million) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    Sha256 pieces;
    for (size_t at = 0, n = 1; at < million.size(); at += n, n = n * 3 % 1000 + 1)
        pieces.update(million.data() + at, std::min(n, million.size() - at));
    CHECK(pieces.hex() == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    // 55, 56 and 64 bytes: the lengths where the padding changes shape.
    CHECK(sha256Hex(std::string(55, 'x')) != sha256Hex(std::string(56, 'x')));
    CHECK(sha256Hex(std::string(64, 'a')) == "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb");
}

TEST_CASE("versions are compared as numbers") {
    using updates::compareVersions;
    using updates::parseVersion;
    CHECK(parseVersion("v0.1.123") == std::vector<int>{0, 1, 123});
    CHECK(parseVersion("0.1.9") == std::vector<int>{0, 1, 9});
    CHECK(parseVersion(" 1.2 ") == std::vector<int>{1, 2});
    CHECK(parseVersion("").empty());
    CHECK(parseVersion("android-preview").empty());
    CHECK(parseVersion("0.2.0-beta1").empty());
    CHECK(parseVersion("1..2").empty());
    CHECK(parseVersion("1.2.").empty());
    CHECK(parseVersion("1.99999999999").empty());
    CHECK(compareVersions(parseVersion("0.1.10"), parseVersion("0.1.9")) > 0);
    CHECK(compareVersions(parseVersion("0.1.9"), parseVersion("0.1.10")) < 0);
    CHECK(compareVersions(parseVersion("0.2"), parseVersion("0.1.500")) > 0);
    CHECK(compareVersions(parseVersion("1.0"), parseVersion("1.0.0")) == 0);
    CHECK(updates::isDevelopmentVersion("0.1.0"));
    CHECK(updates::isDevelopmentVersion("local"));
    CHECK_FALSE(updates::isDevelopmentVersion("0.1.1"));
}

TEST_CASE("each platform's file, checksums.txt, and where downloads may come from") {
    CHECK(updates::assetName("android", "0.1.9") == "Firefin-0.1.9.apk");
    CHECK(updates::assetName("linux", "0.1.9") == "Firefin-x86_64.AppImage");
    CHECK(updates::assetName("macos", "0.1.9") == "Firefin-mac.zip");
    CHECK(updates::assetName("windows", "0.1.9").empty());

    const std::string a(64, 'a'), b = std::string(63, 'B') + "0";
    const std::string sums = a + "  Firefin-0.1.9.apk\n" + b + " *Firefin-mac.zip\r\nnot a line\n" +
                             std::string(64, 'z') + "  bad-hash\n" + std::string(63, 'c') + "  short\n";
    CHECK(updates::checksumFor(sums, "Firefin-0.1.9.apk") == a);
    CHECK(updates::checksumFor(sums, "Firefin-mac.zip") == std::string(63, 'b') + "0");
    CHECK(updates::checksumFor(sums, "Firefin-x86_64.AppImage").empty());
    CHECK(updates::checksumFor(sums, "bad-hash").empty());
    CHECK(updates::checksumFor(sums, "short").empty());

    CHECK(updates::isReleaseUrl("https://github.com/dxtchman/Firefin/releases/download/v0.1.9/Firefin-mac.zip"));
    CHECK(updates::isReleaseUrl("https://release-assets.githubusercontent.com/github-production-release-asset/1/2?sig=3"));
    CHECK(updates::isReleaseUrl("https://objects.githubusercontent.com/x"));
    CHECK_FALSE(updates::isReleaseUrl("http://github.com/dxtchman/Firefin/releases/download/v0.1.9/Firefin-mac.zip"));
    CHECK_FALSE(updates::isReleaseUrl("https://github.com.evil.example/x"));
    CHECK_FALSE(updates::isReleaseUrl("https://evilgithubusercontent.com/x"));
    CHECK_FALSE(updates::isReleaseUrl("https://githubusercontent.com.evil.example/x"));
    CHECK_FALSE(updates::isReleaseUrl("https://github.com:8443/x"));
    CHECK_FALSE(updates::isReleaseUrl("file:///etc/passwd"));
    CHECK_FALSE(updates::isReleaseUrl(""));
}

TEST_CASE("a newer release is found, with this platform's file") {
    for (const auto& [platform, file, size] : std::vector<std::tuple<std::string, std::string, int>>{
             {"android", "Firefin-0.1.9.apk", 300000}, {"linux", "Firefin-x86_64.AppImage", 200000}, {"macos", "Firefin-mac.zip", 150000}}) {
        Fixture f(platform);
        Json before = f.status();
        CHECK(before["state"] == "idle");
        CHECK(before["current"] == "0.1.5");
        CHECK(before["latest"] == "");
        CHECK(before["available"] == false);
        CHECK(before["auto"] == true);
        CHECK(f.hub.apiAsks == 0);  // nothing is asked until the app says so

        Json r = f.ok("app.update.check");
        CHECK(r["state"] == "idle");
        CHECK(r["current"] == "0.1.5");
        CHECK(r["latest"] == "0.1.9");
        CHECK(r["available"] == true);
        CHECK(r["notes"] == "Faster start\nFixes for the queue");
        CHECK(r["size"] == size);
        CHECK(r["asset"] == file);
        CHECK(r["page"] == "https://github.com/dxtchman/Firefin/releases/tag/v0.1.9");
        CHECK(r["development"] == false);
        CHECK(r["checkedAt"].get<long long>() > 1700000000);
        CHECK(f.hub.apiAsks == 1);

        // GitHub is told the app's name and version, and nothing about the person or the device.
        const HttpRequest& asked = f.hub.seen.at(0);
        CHECK(asked.method == "GET");
        CHECK(asked.url == "https://api.github.com/repos/dxtchman/Firefin/releases/latest");
        bool agent = false;
        for (const auto& [k, v] : asked.headers) {
            if (k == "User-Agent") {
                agent = true;
                CHECK(v == "Firefin/0.1.5");
            }
            CHECK(k != "Authorization");
            CHECK(v.find("Andy") == std::string::npos);
            CHECK(v.find(f.ok("core.info")["deviceId"].get<std::string>()) == std::string::npos);
        }
        CHECK(agent);

        // Asked again straight away: the same answer, without asking GitHub again.
        CHECK(f.ok("app.update.check")["latest"] == "0.1.9");
        CHECK(f.hub.apiAsks == 1);
        const auto seen = f.seen();
        REQUIRE(seen.size() >= 2);
        CHECK(seen.front()["state"] == "checking");
        CHECK(seen.back()["state"] == "idle");
        CHECK(seen.back()["available"] == true);
    }
}

TEST_CASE("never a downgrade, a pre-release, a draft or a development build") {
    {
        Fixture f("linux", "0.1.9");
        Json r = f.ok("app.update.check");
        CHECK(r["latest"] == "0.1.9");
        CHECK(r["available"] == false);
        CHECK(r["notes"] == "");
    }
    {
        Fixture f("linux", "0.1.12");  // a newer build than the release (a branch's)
        CHECK(f.ok("app.update.check")["available"] == false);
        Json e = f.fail("app.update.download", {{"wait", true}});
        CHECK(e["code"] == "unsupported");
        CHECK(e["message"] == "Firefin is up to date");
    }
    {
        Fixture f("linux", "0.1.10");  // 10 is newer than 9, though "10" sorts before "9" as text
        CHECK(f.ok("app.update.check")["available"] == false);
    }
    {
        Fixture f;
        f.hub.prerelease = true;
        Json r = f.ok("app.update.check");
        CHECK(r["available"] == false);
        CHECK(r["latest"] == "");
    }
    {
        Fixture f;
        f.hub.draft = true;
        CHECK(f.ok("app.update.check")["available"] == false);
    }
    {
        Fixture f;
        f.hub.tag = "v0.2.0-beta1";
        CHECK(f.ok("app.update.check")["available"] == false);
    }
    {
        Fixture f;
        f.hub.tag = "android-preview";
        CHECK(f.ok("app.update.check")["available"] == false);
    }
    {
        // A build made by hand says what's out, but never offers it or fetches it.
        Fixture f("linux", "0.1.0");
        Json r = f.ok("app.update.check");
        CHECK(r["development"] == true);
        CHECK(r["latest"] == "0.1.9");
        CHECK(r["available"] == false);
        f.ok("app.update.start", {{"selfUpdate", true}});
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
        CHECK(f.hub.fileOpens == 0);
        CHECK(f.hub.apiAsks == 1);
    }
}

TEST_CASE("a check that fails says why") {
    {
        Fixture f;
        f.hub.offline = true;
        Json e = f.fail("app.update.check");
        CHECK(e["code"] == "network");
        CHECK(e["message"].get<std::string>().find("GitHub") != std::string::npos);
        Json s = f.status();
        CHECK(s["state"] == "failed");
        CHECK(s["error"] == e["message"]);
        // Back again: the next check works.
        f.hub.offline = false;
        CHECK(f.ok("app.update.check")["available"] == true);
        CHECK(f.status()["state"] == "idle");
    }
    {
        Fixture f;
        f.hub.apiStatus = 403;  // asked too often
        Json e = f.fail("app.update.check");
        CHECK(e["code"] == "http");
        CHECK(e["status"] == 403);
    }
    {
        Fixture f;
        f.hub.apiStatus = 404;  // no release yet: up to date
        Json r = f.ok("app.update.check");
        CHECK(r["available"] == false);
        CHECK(r["latest"] == "");
    }
    {
        Fixture f;
        f.hub.apiBody = "<html>not json";
        CHECK(f.fail("app.update.check")["code"] == "parse");
    }
}

TEST_CASE("files are only ever taken from GitHub over https") {
    for (const char* at : {"http://github.com/dxtchman/Firefin/releases/download/", "https://example.com/Firefin/"}) {
        Fixture f;
        f.hub.filesAt = at;
        Json r = f.ok("app.update.check");
        CHECK(r["available"] == true);  // the release is newer, but it has nothing to fetch
        CHECK(r["asset"] == "");
        Json e = f.fail("app.update.download", {{"wait", true}});
        CHECK(e["message"].get<std::string>().find("no download") != std::string::npos);
        CHECK(f.hub.fileOpens == 0);
        CHECK(f.hub.checksumAsks == 0);
    }
}

TEST_CASE("what was saved about a release is checked again before anything is fetched") {
    const std::string good = "https://github.com/dxtchman/Firefin/releases/download/v0.1.9/";
    for (const Json& saved : std::vector<Json>{
             // Another host's file, a name that isn't the release's, a path out of the folder, checksums over http.
             {{"version", "0.1.9"}, {"asset", "Firefin-x86_64.AppImage"}, {"url", "https://example.com/Firefin-x86_64.AppImage"},
              {"checksumsUrl", good + "checksums.txt"}, {"size", 200000}},
             {{"version", "0.1.9"}, {"asset", "something-else.AppImage"}, {"url", good + "something-else.AppImage"},
              {"checksumsUrl", good + "checksums.txt"}, {"size", 200000}},
             {{"version", "0.1.9"}, {"asset", "../../Firefin-x86_64.AppImage"}, {"url", good + "Firefin-x86_64.AppImage"},
              {"checksumsUrl", good + "checksums.txt"}, {"size", 200000}},
             {{"version", "0.1.9"}, {"asset", "Firefin-x86_64.AppImage"}, {"url", good + "Firefin-x86_64.AppImage"},
              {"checksumsUrl", "http://github.com/checksums.txt"}, {"size", 200000}}}) {
        Fixture f;
        f.ok("settings.set", {{"key", "updates.release"}, {"value", saved}});
        f.ok("settings.set", {{"key", "updates.checkedAt"}, {"value", nowSeconds()}});
        Json s = f.status();
        CHECK(s["latest"] == "0.1.9");
        CHECK(s["asset"] == "");
        Json e = f.fail("app.update.download", {{"wait", true}});
        CHECK(e["message"].get<std::string>().find("no download") != std::string::npos);
        CHECK(f.hub.fileOpens == 0);
        CHECK(f.hub.seen.empty());
    }
}

TEST_CASE("downloading: progress, the checksum, ready with the file") {
    Fixture f("android");
    // Left from an older update.
    writeFile(f.dir / "updates" / "0.1.7" / "Firefin-0.1.7.apk", "old");
    f.ok("app.update.check");
    Json r = f.ok("app.update.download", {{"wait", true}});
    CHECK(r["state"] == "ready");
    CHECK(r["available"] == true);
    const std::string file = r["file"];
    CHECK(std::filesystem::path(file) == f.downloaded("Firefin-0.1.9.apk"));
    CHECK(readFile(file) == f.hub.files["Firefin-0.1.9.apk"]);
    CHECK_FALSE(std::filesystem::exists(file + ".part"));
    CHECK_FALSE(std::filesystem::exists(f.dir / "updates" / "0.1.7"));
    CHECK(f.hub.checksumAsks == 1);
    CHECK(f.hub.fileOpens == 1);
    CHECK(f.hub.offsets == std::vector<long long>{0});

    // The events: downloading with the percent going up, then ready.
    int last = -1, downloading = 0;
    for (const Json& e : f.seen()) {
        if (e["state"] != "downloading") continue;
        downloading++;
        CHECK(e["percent"].get<int>() >= last);
        last = e["percent"].get<int>();
        CHECK(e["received"].get<long long>() <= 300000);
    }
    CHECK(downloading > 10);
    CHECK(last == 100);
    CHECK(f.seen().back()["state"] == "ready");
    CHECK(f.seen().back()["file"] == file);
    CHECK(f.seen().back()["offer"] == true);

    // Asked for again: it's there already.
    CHECK(f.ok("app.update.download", {{"wait", true}})["state"] == "ready");
    CHECK(f.hub.fileOpens == 1);
    // The banner was shown: not offered again.
    CHECK(f.ok("app.update.offered")["offer"] == false);
    CHECK(f.status()["state"] == "ready");
}

TEST_CASE("downloading without a check first checks") {
    Fixture f("macos");
    Json r = f.ok("app.update.download", {{"wait", true}});
    CHECK(r["state"] == "ready");
    CHECK(f.hub.apiAsks == 1);
    CHECK(readFile(f.downloaded("Firefin-mac.zip")) == f.hub.files["Firefin-mac.zip"]);
}

TEST_CASE("a download carries on from what's already there") {
    Fixture f;
    const std::string& data = f.hub.files["Firefin-x86_64.AppImage"];
    f.ok("app.update.check");
    writeFile(f.downloaded("Firefin-x86_64.AppImage.part"), data.substr(0, 120000));
    CHECK(f.ok("app.update.download", {{"wait", true}})["state"] == "ready");
    CHECK(f.hub.offsets == std::vector<long long>{120000});
    bool ranged = false;
    for (const auto& [k, v] : f.hub.fileHeaders.at(0)) ranged = ranged || (k == "Range" && v == "bytes=120000-");
    CHECK(ranged);
    CHECK(readFile(f.downloaded("Firefin-x86_64.AppImage")) == data);
}

TEST_CASE("a download carries on when the connection drops") {
    Fixture f;
    f.hub.dropAfter = 70000;  // every connection breaks after this much
    f.ok("app.update.check");
    CHECK(f.ok("app.update.download", {{"wait", true}})["state"] == "ready");
    CHECK(f.hub.offsets == std::vector<long long>{0, 70000, 140000});
    CHECK(readFile(f.downloaded("Firefin-x86_64.AppImage")) == f.hub.files["Firefin-x86_64.AppImage"]);
}

TEST_CASE("a download that keeps failing says so, and carries on next time") {
    Fixture f;
    f.ok("app.update.check");
    // The first connection gives 50000 bytes and breaks; then nothing answers.
    f.hub.dropAfter = 50000;
    f.hub.goodOpens = 1;
    Json e = f.fail("app.update.download", {{"wait", true}});
    CHECK(e["code"] == "network");
    CHECK(e["message"].get<std::string>().find("kept stopping") != std::string::npos);
    Json s = f.status();
    CHECK(s["state"] == "failed");
    CHECK(s["error"] == e["message"]);
    CHECK(std::filesystem::file_size(f.downloaded("Firefin-x86_64.AppImage.part")) == 50000);

    // The network is back: the rest comes down.
    f.hub.goodOpens = -1;
    f.hub.dropAfter = -1;
    f.hub.offsets.clear();
    CHECK(f.ok("app.update.download", {{"wait", true}})["state"] == "ready");
    CHECK(f.hub.offsets == std::vector<long long>{50000});
    CHECK(readFile(f.downloaded("Firefin-x86_64.AppImage")) == f.hub.files["Firefin-x86_64.AppImage"]);
}

TEST_CASE("a server that ignores the range starts the file again") {
    Fixture f;
    const std::string& data = f.hub.files["Firefin-x86_64.AppImage"];
    f.ok("app.update.check");
    writeFile(f.downloaded("Firefin-x86_64.AppImage.part"), data.substr(0, 90000));
    f.hub.ignoreRange = true;
    CHECK(f.ok("app.update.download", {{"wait", true}})["state"] == "ready");
    CHECK(readFile(f.downloaded("Firefin-x86_64.AppImage")) == data);
}

TEST_CASE("a download that doesn't match the release's checksum is thrown away") {
    {
        Fixture f;
        f.ok("app.update.check");
        f.hub.checksums = std::string(64, '0') + "  Firefin-x86_64.AppImage\n";
        Json e = f.fail("app.update.download", {{"wait", true}});
        CHECK(e["message"].get<std::string>().find("checksum") != std::string::npos);
        CHECK(f.status()["state"] == "failed");
        CHECK_FALSE(std::filesystem::exists(f.downloaded("Firefin-x86_64.AppImage")));
        CHECK_FALSE(std::filesystem::exists(f.downloaded("Firefin-x86_64.AppImage.part")));
    }
    {
        // A piece left there that isn't this file's start: carried on from, found wrong, fetched again whole.
        Fixture f;
        f.ok("app.update.check");
        writeFile(f.downloaded("Firefin-x86_64.AppImage.part"), std::string(60000, 'x'));
        CHECK(f.ok("app.update.download", {{"wait", true}})["state"] == "ready");
        CHECK(f.hub.offsets == std::vector<long long>{60000, 0});
        CHECK(readFile(f.downloaded("Firefin-x86_64.AppImage")) == f.hub.files["Firefin-x86_64.AppImage"]);
    }
    {
        // A whole file left there with the right size and the wrong bytes.
        Fixture f;
        f.ok("app.update.check");
        writeFile(f.downloaded("Firefin-x86_64.AppImage"), std::string(200000, 'x'));
        CHECK(f.ok("app.update.download", {{"wait", true}})["state"] == "ready");
        CHECK(readFile(f.downloaded("Firefin-x86_64.AppImage")) == f.hub.files["Firefin-x86_64.AppImage"]);
    }
}

TEST_CASE("a release without checksums isn't installed") {
    {
        Fixture f;
        f.hub.checksums.clear();
        f.ok("app.update.check");
        Json e = f.fail("app.update.download", {{"wait", true}});
        CHECK(e["message"].get<std::string>().find("checksums") != std::string::npos);
        CHECK(f.hub.fileOpens == 0);
    }
    {
        Fixture f;
        f.hub.checksums = sha256Hex("something else") + "  Firefin-mac.zip\n";
        f.ok("app.update.check");
        Json e = f.fail("app.update.download", {{"wait", true}});
        CHECK(e["message"].get<std::string>().find("Firefin-x86_64.AppImage") != std::string::npos);
        CHECK(f.hub.fileOpens == 0);
    }
}

TEST_CASE("by itself: a check that fails shows in the status, not nothing") {
    Fixture f;
    f.hub.offline = true;
    f.ok("app.update.start", {{"selfUpdate", true}});
    Json s = f.waitFor("failed");
    CHECK(s["error"].get<std::string>().find("GitHub") != std::string::npos);
    // Back online: a check works and clears it.
    f.hub.offline = false;
    CHECK(f.ok("app.update.check")["available"] == true);
    CHECK(f.status()["state"] == "idle");
}

TEST_CASE("by itself: checked at start, downloaded, and the app is told it's ready") {
    Fixture f;
    Json started = f.ok("app.update.start", {{"selfUpdate", true}});
    CHECK(started["selfUpdate"] == true);
    CHECK_FALSE(started.contains("updatedTo"));
    Json s = f.waitFor("ready");
    CHECK(s["latest"] == "0.1.9");
    CHECK(s["offer"] == true);
    CHECK(readFile(s["file"].get<std::string>()) == f.hub.files["Firefin-x86_64.AppImage"]);
    CHECK(f.hub.apiAsks == 1);
    const auto seen = f.seen();
    CHECK(seen.back()["state"] == "ready");
    CHECK(seen.back()["offer"] == true);

    // The app starts again: the download is still there (checked again), and GitHub isn't asked so soon.
    f.start("linux", "0.1.5");
    f.ok("app.update.start", {{"selfUpdate", true}});
    s = f.waitFor("ready");
    CHECK(s["latest"] == "0.1.9");
    CHECK(f.hub.apiAsks == 1);
    CHECK(f.hub.fileOpens == 1);

    // Installed: the app starts as 0.1.9, says so once, and the download is gone.
    f.start("linux", "0.1.9");
    started = f.ok("app.update.start", {{"selfUpdate", true}});
    CHECK(started["updatedTo"] == "0.1.9");
    CHECK(started["state"] == "idle");
    CHECK(started["available"] == false);
    CHECK_FALSE(std::filesystem::exists(f.dir / "updates" / "0.1.9"));
    CHECK_FALSE(f.ok("app.update.start", {{"selfUpdate", true}}).contains("updatedTo"));
    f.start("linux", "0.1.9");
    CHECK_FALSE(f.ok("app.update.start", {{"selfUpdate", true}}).contains("updatedTo"));
}

TEST_CASE("by itself: again when the last check is old enough, not before") {
    Fixture f("linux", "0.1.5", false);
    // The last check was a moment ago: starting doesn't ask again.
    f.start("linux", "0.1.5");
    f.ok("settings.set", {{"key", "updates.checkedAt"}, {"value", nowSeconds()}});
    f.ok("app.update.start", {{"selfUpdate", true}});
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    CHECK(f.hub.apiAsks == 0);

    // Checked seven hours ago: asked at start.
    f.start("linux", "0.1.5");
    f.ok("settings.set", {{"key", "updates.checkedAt"}, {"value", nowSeconds() - 7 * 3600}});
    f.ok("app.update.start", {{"selfUpdate", true}});
    f.waitFor("ready");
    CHECK(f.hub.apiAsks == 1);

    // While the app runs (every second here, for the test): a newer release replaces the one that was ready.
    f.start("linux", "0.1.5", 1);
    f.ok("app.update.start", {{"selfUpdate", true}});
    f.waitFor("ready");
    {
        std::lock_guard<std::mutex> lock(f.hub.mutex);
        f.hub.files["Firefin-x86_64.AppImage"] = bytes(210000, 9);
        f.hub.tag = "v0.1.11";
        f.sums();
    }
    Json s;
    for (int i = 0; i < 1000; ++i) {
        s = f.status();
        if (s["state"] == "ready" && s["latest"] == "0.1.11") break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(s["latest"] == "0.1.11");
    REQUIRE(s["state"] == "ready");
    CHECK(readFile(s["file"].get<std::string>()) == bytes(210000, 9));
    CHECK_FALSE(std::filesystem::exists(f.dir / "updates" / "0.1.9"));
    CHECK(s["offer"] == true);
}

TEST_CASE("by itself only while updates.auto is on") {
    Fixture f;
    f.ok("settings.set", {{"key", "updates.auto"}, {"value", false}});
    CHECK(f.ok("app.update.start", {{"selfUpdate", true}})["auto"] == false);
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    CHECK(f.hub.apiAsks == 0);
    // Asked for by hand, it still checks; nothing downloads by itself.
    CHECK(f.ok("app.update.check")["available"] == true);
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    CHECK(f.hub.fileOpens == 0);
    // Switched on: it gets on with it.
    f.ok("settings.set", {{"key", "updates.auto"}, {"value", true}});
    f.waitFor("ready");
}

TEST_CASE("the phone downloads by itself only off mobile data") {
    Fixture f("android");
    f.ok("music.network", {{"metered", true}});
    f.ok("app.update.start", {{"selfUpdate", true}});
    Json s;
    for (int i = 0; i < 1000; ++i) {
        s = f.status();
        if (s["available"] == true && s["state"] == "idle") break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK(s["available"] == true);  // it knows there's one
    CHECK(s["state"] == "idle");
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    CHECK(f.status()["state"] == "idle");
    CHECK(f.hub.fileOpens == 0);

    // On Wi-Fi: it comes down.
    f.ok("music.network", {{"metered", false}});
    s = f.waitFor("ready");
    CHECK(readFile(s["file"].get<std::string>()) == f.hub.files["Firefin-0.1.9.apk"]);
}

TEST_CASE("a download started by itself stops on mobile data and carries on off it") {
    Fixture f("android");
    f.hub.files["Firefin-0.1.9.apk"] = bytes(8 * 1024 * 1024, 7);
    f.sums();
    f.hub.slowMs = 2;  // a slow line: the whole file would take four seconds
    f.ok("app.update.start", {{"selfUpdate", true}});
    const auto part = f.downloaded("Firefin-0.1.9.apk.part");
    for (int i = 0; i < 2000 && (!std::filesystem::exists(part) || std::filesystem::file_size(part) < 40000); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    // The phone leaves Wi-Fi: the download stops where it is.
    f.ok("music.network", {{"metered", true}});
    Json s = f.waitFor("idle");
    CHECK(s["available"] == true);
    REQUIRE(std::filesystem::exists(part));
    const long long had = static_cast<long long>(std::filesystem::file_size(part));
    CHECK(had >= 40000);
    CHECK(had < 8 * 1024 * 1024);
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    CHECK(static_cast<long long>(std::filesystem::file_size(part)) == had);
    CHECK(f.hub.fileOpens == 1);

    // Back on Wi-Fi: the rest comes down from there.
    f.hub.slowMs = 0;
    f.ok("music.network", {{"metered", false}});
    s = f.waitFor("ready");
    CHECK(f.hub.offsets == std::vector<long long>{0, had});
    CHECK(readFile(s["file"].get<std::string>()) == f.hub.files["Firefin-0.1.9.apk"]);
}

TEST_CASE("on mobile data the phone downloads when asked") {
    Fixture f("android");
    f.ok("music.network", {{"metered", true}});
    f.ok("app.update.check");
    CHECK(f.ok("app.update.download", {{"wait", true}})["state"] == "ready");
}

TEST_CASE("an app that can't install updates is told one is out, and nothing is fetched") {
    Fixture f;
    Json started = f.ok("app.update.start", {{"selfUpdate", false}, {"why", "Firefin isn't running from its AppImage"}});
    CHECK(started["selfUpdate"] == false);
    CHECK(started["why"] == "Firefin isn't running from its AppImage");
    Json s;
    for (int i = 0; i < 1000; ++i) {
        s = f.status();
        if (s["available"] == true && s["state"] == "idle") break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK(s["available"] == true);
    CHECK(s["offer"] == true);
    CHECK(s["page"] == "https://github.com/dxtchman/Firefin/releases/tag/v0.1.9");
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    CHECK(f.hub.fileOpens == 0);
    CHECK(f.ok("app.update.offered")["offer"] == false);
}

TEST_CASE("a download the app can't use is thrown away and not fetched again by itself") {
    Fixture f("linux", "0.1.5", false);
    f.start("linux", "0.1.5", 1);
    f.ok("app.update.start", {{"selfUpdate", true}});
    Json s = f.waitFor("ready");
    const std::string file = s["file"];
    s = f.ok("app.update.discard", {{"why", "It isn't a Firefin for this computer"}});
    CHECK(s["state"] == "failed");
    CHECK(s["error"] == "It isn't a Firefin for this computer");
    CHECK_FALSE(std::filesystem::exists(file));
    const int opens = f.hub.fileOpens;
    std::this_thread::sleep_for(std::chrono::milliseconds(2300));  // two more checks go by
    CHECK(f.hub.fileOpens == opens);
    CHECK(f.hub.apiAsks >= 2);
    // The next release is fetched as usual.
    {
        std::lock_guard<std::mutex> lock(f.hub.mutex);
        f.hub.tag = "v0.1.10";
    }
    for (int i = 0; i < 1000; ++i) {
        s = f.status();
        if (s["state"] == "ready") break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(s["state"] == "ready");
    CHECK(s["latest"] == "0.1.10");
}

TEST_CASE("a saved download that changed on disk isn't offered") {
    Fixture f;
    f.ok("app.update.check");
    const std::string file = f.ok("app.update.download", {{"wait", true}})["file"];
    writeFile(file, std::string(200000, 'x'));
    f.start("linux", "0.1.5");
    f.ok("settings.set", {{"key", "updates.auto"}, {"value", false}});
    f.ok("app.update.start", {{"selfUpdate", true}});
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    Json s = f.status();
    CHECK(s["state"] == "idle");
    CHECK_FALSE(std::filesystem::exists(file));
}

TEST_CASE("closing the app stops a download at once, and the next start carries on") {
    Fixture f;
    f.hub.files["Firefin-x86_64.AppImage"] = bytes(8 * 1024 * 1024, 5);
    f.sums();
    f.hub.slowMs = 2;  // a slow line: the whole file would take four seconds
    f.ok("app.update.check");
    CHECK(f.ok("app.update.download")["state"] == "downloading");
    const auto part = f.downloaded("Firefin-x86_64.AppImage.part");
    for (int i = 0; i < 2000 && (!std::filesystem::exists(part) || std::filesystem::file_size(part) < 40000); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    const auto t0 = std::chrono::steady_clock::now();
    f.core.reset();
    CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::seconds(2));
    REQUIRE(std::filesystem::exists(part));
    const long long had = static_cast<long long>(std::filesystem::file_size(part));
    CHECK(had >= 40000);
    CHECK(had < 8 * 1024 * 1024);
    CHECK_FALSE(std::filesystem::exists(f.downloaded("Firefin-x86_64.AppImage")));

    // The app starts again, and by itself carries on from where it stopped.
    f.hub.slowMs = 0;
    f.hub.offsets.clear();
    f.start("linux", "0.1.5");
    f.ok("app.update.start", {{"selfUpdate", true}});
    f.waitFor("ready");
    CHECK(f.hub.offsets == std::vector<long long>{had});
    CHECK(f.hub.apiAsks == 1);
    CHECK(readFile(f.downloaded("Firefin-x86_64.AppImage")) == f.hub.files["Firefin-x86_64.AppImage"]);
}
