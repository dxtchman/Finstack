// The desktop HTTP client against a real local HTTP server that acts like Jellyfin.
#include <doctest.h>

#ifdef FINSTACK_HAS_HTTPLIB

#include <httplib.h>

#include <mutex>
#include <thread>

#include "fake_server.hpp"
#include "finstack/core.hpp"

using namespace finstack;

TEST_CASE("end to end over real HTTP") {
    httplib::Server http;
    std::string lastAuth;
    http.Get("/System/Info/Public", [](const httplib::Request&, httplib::Response& res) {
        res.set_content(fstest::fixture("jellyfin/system_info_public.json"), "application/json");
    });
    http.Post("/Users/AuthenticateByName", [&](const httplib::Request& req, httplib::Response& res) {
        lastAuth = req.get_header_value("Authorization");
        if (req.get_header_value("Content-Type") != "application/json" ||
            req.body.find("\"Pw\":\"hunter2\"") == std::string::npos) {
            res.status = 401;
            return;
        }
        res.set_content(fstest::fixture("jellyfin/authenticate_by_name.json"), "application/json");
    });
    http.Get("/UserViews", [](const httplib::Request& req, httplib::Response& res) {
        if (req.get_param_value("userId") != "0f1e2d3c4b5a69788796a5b4c3d2e1f0" ||
            req.get_header_value("Authorization").find("Token=\"6c2f1d7e9b8a4c3d2e1f0a9b8c7d6e5f\"") ==
                std::string::npos) {
            res.status = 401;
            return;
        }
        res.set_content(fstest::fixture("jellyfin/user_views.json"), "application/json");
    });

    const int port = http.bind_to_any_port("127.0.0.1");
    REQUIRE(port > 0);
    std::thread thread([&] { http.listen_after_bind(); });
    http.wait_until_ready();

    {
        CoreConfig c;
        c.dataDir = ":memory:";
        c.deviceName = "CI";
        Core core(c);

        const std::string address = "127.0.0.1:" + std::to_string(port);
        Json found = core.call("server.discover", {{"address", address}});
        INFO(found.dump());
        REQUIRE(found["ok"] == true);
        CHECK(found["result"]["url"] == "http://" + address);

        Json acc = core.call("auth.signIn",
                             {{"server", found["result"]}, {"username", "andy"}, {"password", "hunter2"}});
        INFO(acc.dump());
        REQUIRE(acc["ok"] == true);
        CHECK(lastAuth.find("Client=\"Finstack\"") != std::string::npos);

        Json libs = core.call("libraries.list", {{"refresh", true}});
        REQUIRE(libs["ok"] == true);
        CHECK(libs["result"]["libraries"].size() == 4);

        // Nothing listening: a network error, quickly.
        Json none = core.call("server.discover", {{"address", "http://127.0.0.1:1"}});
        CHECK(none["error"]["code"] == "network");
    }

    http.stop();
    thread.join();
}

TEST_CASE("the desktop client streams files with ranges") {
    httplib::Server http;
    std::string data(3 * 1024 * 1024 + 5, '\0');
    for (size_t i = 0; i < data.size(); ++i) data[i] = static_cast<char>(i * 13);
    std::vector<std::string> ranges;
    std::mutex m;
    http.Get("/Videos/x/stream", [&](const httplib::Request& req, httplib::Response& res) {
        {
            std::lock_guard<std::mutex> lock(m);
            ranges.push_back(req.get_header_value("Range"));
        }
        res.set_content(data, "video/x-matroska");
    });
    const int port = http.bind_to_any_port("127.0.0.1");
    REQUIRE(port > 0);
    std::thread thread([&] { http.listen_after_bind(); });
    http.wait_until_ready();
    {
        auto t = std::shared_ptr<StreamTransport>(makeBuiltinStreamTransport());
        ByteStream s(t, "http://127.0.0.1:" + std::to_string(port) + "/Videos/x/stream?static=true", {});
        REQUIRE(s.open());
        CHECK(s.size() == static_cast<long long>(data.size()));
        std::string buf(4096, '\0');
        REQUIRE(s.read(buf.data(), buf.size()) > 0);
        CHECK(buf.substr(0, 100) == data.substr(0, 100));

        REQUIRE(s.seek(3 * 1024 * 1024));
        std::string tail;
        while (true) {
            long long n = s.read(buf.data(), buf.size());
            REQUIRE(n >= 0);
            if (n == 0) break;
            tail.append(buf.data(), static_cast<size_t>(n));
        }
        CHECK(tail == data.substr(3 * 1024 * 1024));
        std::lock_guard<std::mutex> lock(m);
        REQUIRE(ranges.size() == 2);
        CHECK(ranges[1] == "bytes=3145728-");

        ByteStream none(t, "http://127.0.0.1:1/x", {});
        CHECK_FALSE(none.open());
    }
    http.stop();
    thread.join();
}

TEST_CASE("the desktop's WebSockets: open, both ways, closed") {
    httplib::Server http;
    std::mutex m;
    std::vector<std::string> heard;
    std::string auth, key;
    http.WebSocket("/socket", [&](const httplib::Request& req, httplib::ws::WebSocket& ws) {
        {
            std::lock_guard<std::mutex> lock(m);
            auth = req.get_header_value("Authorization");
            key = req.get_param_value("api_key");
        }
        ws.send(R"({"MessageType":"ForceKeepAlive","Data":60})");
        std::string msg;
        while (ws.read(msg) == httplib::ws::ReadResult::Text) {
            std::lock_guard<std::mutex> lock(m);
            heard.push_back(msg);
        }
    });
    const int port = http.bind_to_any_port("127.0.0.1");
    REQUIRE(port > 0);
    std::thread thread([&] { http.listen_after_bind(); });
    http.wait_until_ready();

    auto sockets = makeBuiltinSocketTransport();
    REQUIRE(sockets);
    std::mutex em;
    std::vector<std::pair<SocketEvent, std::string>> events;
    const auto count = [&](SocketEvent e) {
        std::lock_guard<std::mutex> lock(em);
        return std::count_if(events.begin(), events.end(), [&](const auto& x) { return x.first == e; });
    };
    const auto wait = [](auto fn) {
        for (int i = 0; i < 250 && !fn(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        return fn();
    };
    {
        auto socket = sockets->open("ws://127.0.0.1:" + std::to_string(port) + "/socket?api_key=k1&deviceId=d1",
                                    {{"Authorization", "MediaBrowser Token=\"k1\""}},
                                    [&](SocketEvent e, const std::string& text) {
                                        std::lock_guard<std::mutex> lock(em);
                                        events.emplace_back(e, text);
                                    });
        REQUIRE(socket);
        REQUIRE(wait([&] { return count(SocketEvent::Open) == 1 && count(SocketEvent::Text) == 1; }));
        {
            std::lock_guard<std::mutex> lock(em);
            CHECK(events[1].second == R"({"MessageType":"ForceKeepAlive","Data":60})");
        }
        CHECK(socket->send(R"({"MessageType":"KeepAlive"})"));
        REQUIRE(wait([&] {
            std::lock_guard<std::mutex> lock(m);
            return heard.size() == 1;
        }));
        std::lock_guard<std::mutex> lock(m);
        CHECK(heard[0] == R"({"MessageType":"KeepAlive"})");
        CHECK(key == "k1");
        CHECK(auth == "MediaBrowser Token=\"k1\"");
    }
    // Closed from this side: nothing more is told.
    CHECK(count(SocketEvent::Closed) == 0);

    // Nobody there: it says so.
    auto none = sockets->open("ws://127.0.0.1:1/socket", {}, [&](SocketEvent e, const std::string& text) {
        std::lock_guard<std::mutex> lock(em);
        events.emplace_back(e, text);
    });
    REQUIRE(wait([&] { return count(SocketEvent::Closed) == 1; }));
    none.reset();
    http.stop();
    thread.join();
}

#endif
