// The core through its command bus and through finstack.h, the way the apps use it.
#include <doctest.h>

#include <cstring>
#include <filesystem>
#include <map>

#include "fake_server.hpp"
#include "finstack/core.hpp"
#include "finstack/finstack.h"

using namespace finstack;

namespace {

struct Fixture {
    fstest::FakeJellyfin server;
    std::unique_ptr<Core> core;

    Fixture() {
        CoreConfig c;
        c.dataDir = ":memory:";
        c.platform = "test";
        c.deviceName = "Test phone";
        core = std::make_unique<Core>(c);
        core->setHttp(std::make_unique<fstest::Forward>(server));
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
    Json signIn() {
        Json found = ok("server.discover", {{"address", "192.168.1.20"}});
        return ok("auth.signIn", {{"server", found}, {"username", "andy"}, {"password", "hunter2"}});
    }
};

std::vector<std::string> tabIds(const Json& tabs) {
    std::vector<std::string> out;
    for (const Json& t : tabs["tabs"]) out.push_back(t["id"]);
    return out;
}

} // namespace

TEST_CASE("core.info and unknown commands") {
    Fixture f;
    Json info = f.ok("core.info");
    CHECK(info["version"] == FINSTACK_VERSION_STRING_FOR_TESTS);
    CHECK(info["schema"] == 6);
    CHECK(info["audioEngine"].get<std::string>().rfind("Sonica ", 0) == 0);
    CHECK(info["deviceId"].get<std::string>().size() == 32);
    CHECK(f.fail("no.such")["code"] == "not_found");
    CHECK(f.fail("server.discover")["code"] == "invalid_argument");
}

TEST_CASE("only Profile before signing in") {
    Fixture f;
    CHECK(tabIds(f.ok("tabs.available")) == std::vector<std::string>{"profile"});
    CHECK(f.ok("accounts.list").empty());
}

TEST_CASE("discover, sign in, tabs, libraries, sign out") {
    Fixture f;
    Json found = f.ok("server.discover", {{"address", "192.168.1.20"}});
    CHECK(found["kind"] == "jellyfin");
    CHECK(found["supported"] == true);
    CHECK(found["url"] == "http://192.168.1.20:8096");

    Json bad = f.fail("auth.signIn", {{"server", found}, {"username", "andy"}, {"password", "nope"}});
    CHECK(bad["code"] == "auth");
    CHECK(bad["message"] == "Wrong username or password");

    Json account = f.signIn();
    CHECK(account["userName"] == "andy");
    CHECK(account["server"]["name"] == "Andy's Server");
    const std::string accountId = account["id"];
    CHECK(accountId == "a1b2c3d4e5f60718293a4b5c6d7e8f90.0f1e2d3c4b5a69788796a5b4c3d2e1f0");

    // The bar shows what the server has, in bar order, Profile last.
    CHECK(tabIds(f.ok("tabs.available")) == std::vector<std::string>{"movies_tv", "music", "games", "profile"});

    // Libraries come from the cache made at sign-in: no extra request.
    const size_t before = f.server.count("/UserViews");
    Json libs = f.ok("libraries.list");
    CHECK(f.server.count("/UserViews") == before);
    CHECK(libs["stale"] == false);
    REQUIRE(libs["libraries"].size() == 4);
    CHECK(libs["libraries"][0]["imageUrl"].get<std::string>().find("fillWidth=400") != std::string::npos);

    Json music = f.ok("libraries.list", {{"tab", "music"}});
    REQUIRE(music["libraries"].size() == 1);
    CHECK(music["libraries"][0]["name"] == "Music");

    // Refresh goes to the server; when it is unreachable the cache still answers, marked stale.
    f.ok("libraries.list", {{"refresh", true}});
    CHECK(f.server.count("/UserViews") == before + 1);
    f.server.offline = true;
    Json offline = f.ok("libraries.list", {{"refresh", true}});
    CHECK(offline["stale"] == true);
    CHECK(offline["libraries"].size() == 4);
    CHECK(offline["errors"][0]["code"] == "network");
    f.server.offline = false;

    // Signing in again keeps one account.
    f.signIn();
    CHECK(f.ok("accounts.list").size() == 1);

    f.ok("accounts.remove", {{"accountId", accountId}});
    CHECK(f.server.count("/Sessions/Logout") == 1);
    CHECK(f.ok("accounts.list").empty());
    CHECK(tabIds(f.ok("tabs.available")) == std::vector<std::string>{"profile"});
    CHECK(f.fail("accounts.remove", {{"accountId", accountId}})["code"] == "not_found");
}

TEST_CASE("Emby: signed in with its own headers, asked by its own routes first") {
    Fixture f;
    f.server.productName = "Emby Server";
    f.server.legacy = true;  // Emby has only the routes Jellyfin calls legacy
    Json found = f.ok("server.discover", {{"address", "192.168.1.20:8096"}});
    CHECK(found["kind"] == "emby");
    CHECK(found["supported"] == true);
    Json account = f.ok("auth.signIn", {{"server", found}, {"username", "andy"}, {"password", "hunter2"}});
    CHECK(account["server"]["kind"] == "emby");
    const std::string id = account["id"];
    CHECK(f.ok("libraries.list", {{"refresh", true}})["errors"].empty());
    const size_t before = f.server.seen.size();
    Json home = f.ok("home.rows");
    CHECK(home["errors"].empty());
    CHECK(home["rows"].size() >= 3);
    // No 404 round trips: every home request went straight to a route Emby has.
    for (size_t i = before; i < f.server.seen.size(); i++) {
        const auto& r = f.server.seen[i];
        CHECK(r.url.find("/UserItems/") == std::string::npos);
        bool token = false;
        for (const auto& [k, v] : r.headers)
            if (k == "X-Emby-Token" && v == fstest::FakeJellyfin::kToken) token = true;
        CHECK(token);
    }
    // No Quick Connect on Emby.
    CHECK(f.ok("auth.quickConnect.available", {{"server", found}})["available"] == false);
}

TEST_CASE("a revoked token shows up as auth, with the cache kept") {
    Fixture f;
    f.signIn();
    f.server.tokenRevoked = true;
    Json r = f.ok("libraries.list", {{"refresh", true}});
    CHECK(r["stale"] == true);
    CHECK(r["errors"][0]["code"] == "auth");
    CHECK(r["libraries"].size() == 4);
}

TEST_CASE("settings and themes") {
    Fixture f;
    CHECK(f.ok("settings.get", {{"key", "x"}, {"default", 5}}) == 5);
    f.ok("settings.set", {{"key", "x"}, {"value", {{"a", 1}}}});
    CHECK(f.ok("settings.get", {{"key", "x"}})["a"] == 1);
    f.ok("settings.set", {{"key", "x"}, {"value", nullptr}});
    CHECK(f.ok("settings.get", {{"key", "x"}}).is_null());

    CHECK(f.ok("themes.list").size() == 3);
    CHECK(f.ok("themes.current")["id"] == "cinema");
    CHECK(f.fail("settings.set", {{"key", "ui.theme"}, {"value", "neon"}})["code"] == "not_found");
    f.ok("settings.set", {{"key", "ui.theme"}, {"value", "wave"}});
    CHECK(f.ok("themes.current")["id"] == "wave");

    Json theme = f.ok("themes.get", {{"id", "glass"}});
    CHECK(f.ok("themes.validate", {{"theme", theme}})["valid"] == true);
    theme["colors"].erase("text");
    Json v = f.ok("themes.validate", {{"theme", theme}});
    CHECK(v["valid"] == false);
    CHECK(v["problems"][0] == "colors.text must be #RRGGBB or #AARRGGBB");
}

TEST_CASE("the device id is kept between starts") {
    const auto dir = std::filesystem::temp_directory_path() / "finstack-core-test";
    std::filesystem::remove_all(dir);
    CoreConfig c;
    c.dataDir = dir.string();
    std::string first;
    {
        Core core(c);
        first = core.identity().deviceId;
    }
    {
        Core core(c);
        CHECK(core.identity().deviceId == first);
    }
    std::filesystem::remove_all(dir);
}

// ---------------------------------------------------------------- finstack.h

namespace {

void hostHttp(void* user, const fs_http_request* req, fs_http_reply* reply) {
    auto* server = static_cast<fstest::FakeJellyfin*>(user);
    HttpRequest r;
    r.method = req->method;
    r.url = req->url;
    r.headers = splitHeaderLines(req->headers);
    if (req->body) r.body.assign(req->body, req->body_len);
    HttpResponse res = server->send(r);
    if (!res.answered()) {
        fs_http_reply_fail(reply, res.error.c_str());
        return;
    }
    const std::string headers = joinHeaderLines(res.headers);
    fs_http_reply_set(reply, res.status, headers.c_str(), res.body.data(), res.body.size());
}

std::map<std::string, std::string> g_secrets;
void secretGet(void*, const char* key, fs_secret_reply* reply) {
    auto it = g_secrets.find(key);
    if (it != g_secrets.end()) fs_secret_reply_set(reply, it->second.c_str());
}
void secretPut(void*, const char* key, const char* value) { g_secrets[key] = value; }
void secretRemove(void*, const char* key) { g_secrets.erase(key); }

Json callC(fs_core* core, const char* method, const Json& params) {
    char* out = fs_core_call(core, method, params.dump().c_str());
    Json j = Json::parse(out);
    fs_string_free(out);
    return j;
}

} // namespace

TEST_CASE("finstack.h with the host's HTTP and secret store") {
    char* err = nullptr;
    CHECK(fs_core_create("{not json", &err) == nullptr);
    REQUIRE(err != nullptr);
    fs_string_free(err);

    fs_core* core = fs_core_create(R"({"dataDir":":memory:","platform":"android","deviceName":"S25"})", &err);
    REQUIRE(core != nullptr);
    CHECK(std::strcmp(fs_version(), FINSTACK_VERSION_STRING_FOR_TESTS) == 0);

    fstest::FakeJellyfin server;
    fs_core_set_http(core, hostHttp, &server);
    g_secrets.clear();
    fs_secret_store store{nullptr, secretGet, secretPut, secretRemove};
    fs_core_set_secrets(core, &store);

    Json found = callC(core, "server.discover", {{"address", "192.168.1.20"}});
    REQUIRE(found["ok"] == true);
    Json acc = callC(core, "auth.signIn", {{"server", found["result"]}, {"username", "andy"}, {"password", "hunter2"}});
    REQUIRE(acc["ok"] == true);
    const std::string id = acc["result"]["id"];
    CHECK(g_secrets.at("token." + id) == "6c2f1d7e9b8a4c3d2e1f0a9b8c7d6e5f");

    Json libs = callC(core, "libraries.list", {{"refresh", true}});
    CHECK(libs["result"]["libraries"].size() == 4);

    // Bad JSON params and a NULL method come back as errors, not crashes.
    char* bad = fs_core_call(core, "core.info", "{oops");
    CHECK(Json::parse(bad)["error"]["code"] == "invalid_argument");
    fs_string_free(bad);
    char* none = fs_core_call(core, nullptr, nullptr);
    CHECK(Json::parse(none)["ok"] == false);
    fs_string_free(none);

    callC(core, "accounts.remove", {{"accountId", id}});
    CHECK(g_secrets.empty());
    fs_core_destroy(core);
}

TEST_CASE("Quick Connect: show a code, approve it elsewhere, signed in") {
    Fixture f;
    Json found = f.ok("server.discover", {{"address", "192.168.1.20"}});
    CHECK(f.ok("auth.quickConnect.available", {{"server", found}})["available"] == true);

    Json start = f.ok("auth.quickConnect.start", {{"server", found}});
    CHECK(start["code"] == "482913");
    CHECK(start["server"]["url"] == "http://192.168.1.20:8096");
    CHECK(f.server.last("/QuickConnect/Initiate").method == "POST");
    const std::string secret = start["secret"];

    // Not approved yet: nothing stored.
    CHECK(f.ok("auth.quickConnect.check", {{"server", start["server"]}, {"secret", secret}})["approved"] == false);
    CHECK(f.ok("accounts.list").empty());

    f.server.quickConnectApproved = true;
    Json done = f.ok("auth.quickConnect.check", {{"server", start["server"]}, {"secret", secret}});
    CHECK(done["approved"] == true);
    CHECK(done["account"]["userName"] == "andy");
    CHECK(f.ok("accounts.list").size() == 1);
    CHECK(tabIds(f.ok("tabs.available")) == std::vector<std::string>{"movies_tv", "music", "games", "profile"});

    // A code that ran out.
    CHECK(f.fail("auth.quickConnect.check", {{"server", found}, {"secret", "old"}})["code"] == "not_found");
    CHECK(f.fail("auth.quickConnect.check", {{"server", found}})["code"] == "invalid_argument");
}

TEST_CASE("Quick Connect on Jellyfin 10.8 starts with a GET") {
    Fixture f;
    f.server.quickConnectGetOnly = true;
    Json start = f.ok("auth.quickConnect.start", {{"address", "192.168.1.20"}});
    CHECK(start["code"] == "482913");
    CHECK(f.server.last("/QuickConnect/Initiate").method == "GET");
}
