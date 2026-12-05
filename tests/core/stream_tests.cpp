// Seekable reads for the players: sizes, seeking, dropped connections, servers that ignore Range, stopping.
#include <doctest.h>
#include <chrono>
#include <thread>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "finstack/stream.hpp"

using namespace finstack;

namespace {

std::string pattern(size_t n) {
    std::string s(n, '\0');
    for (size_t i = 0; i < n; ++i) s[i] = static_cast<char>((i * 7 + i / 251) & 0xff);
    return s;
}

// A pretend server holding one file in memory.
struct MemoryTransport : StreamTransport {
    std::string data;
    bool ignoreRange = false;   // always sends the whole file with 200
    long long dropAfter = -1;   // each connection fails after this many bytes
    int failOpens = 0;          // the next opens get no answer
    std::atomic<int> opens{0};
    std::vector<long long> offsets;

    struct Source : ByteSource {
        const std::string& data;
        size_t at;
        long long left;
        std::atomic<bool> cancelled{false};
        Source(const std::string& d, size_t a, long long l) : data(d), at(a), left(l) {}
        long long read(void* buf, size_t n) override {
            if (cancelled) return -1;
            if (left == 0) return -1;
            size_t take = std::min(n, data.size() - at);
            if (left > 0) take = std::min<size_t>(take, static_cast<size_t>(left));
            if (take == 0) return 0;
            std::memcpy(buf, data.data() + at, take);
            at += take;
            if (left > 0) left -= static_cast<long long>(take);
            return static_cast<long long>(take);
        }
        void cancel() override { cancelled = true; }
    };

    StreamOpen open(const std::string&, const Headers& headers, long long offset, int) override {
        ++opens;
        offsets.push_back(offset);
        StreamOpen o;
        if (failOpens > 0) {
            --failOpens;
            o.error = "Connection refused";
            return o;
        }
        bool ranged = false;
        for (const auto& [k, v] : headers) ranged = ranged || k == "Range";
        CHECK(ranged == (offset > 0));
        const long long size = static_cast<long long>(data.size());
        if (ignoreRange || offset == 0) {
            o.status = 200;
            o.headers = {{"Content-Length", std::to_string(size)}};
            o.source = std::make_unique<Source>(data, 0, dropAfter);
        } else if (offset >= size) {
            o.status = 416;
        } else {
            o.status = 206;
            o.headers = {{"Content-Range", "bytes " + std::to_string(offset) + "-" + std::to_string(size - 1) + "/" +
                                               std::to_string(size)},
                         {"Content-Length", std::to_string(size - offset)}};
            o.source = std::make_unique<Source>(data, static_cast<size_t>(offset), dropAfter);
        }
        return o;
    }
};

std::string readAll(ByteStream& s, size_t chunk = 10000) {
    std::string out;
    std::string buf(chunk, '\0');
    while (true) {
        long long n = s.read(buf.data(), buf.size());
        REQUIRE(n >= 0);
        if (n == 0) break;
        out.append(buf.data(), static_cast<size_t>(n));
    }
    return out;
}

std::string readN(ByteStream& s, size_t n) {
    std::string out(n, '\0');
    size_t got = 0;
    while (got < n) {
        long long r = s.read(out.data() + got, n - got);
        REQUIRE(r > 0);
        got += static_cast<size_t>(r);
    }
    return out;
}

} // namespace

TEST_CASE("the whole size from Content-Range or Content-Length") {
    CHECK(streamTotalSize(206, {{"Content-Range", "bytes 100-199/5000"}}, 100) == 5000);
    CHECK(streamTotalSize(206, {{"content-range", "bytes 0-9/*"}}, 0) == -1);
    CHECK(streamTotalSize(200, {{"Content-Length", "1234"}}, 0) == 1234);
    CHECK(streamTotalSize(200, {{"Content-Length", "1234"}}, 500) == 1234);
    CHECK(streamTotalSize(206, {{"Content-Length", "10"}}, 90) == -1);
    CHECK(streamTotalSize(200, {}, 0) == -1);
}

TEST_CASE("reading and seeking") {
    auto t = std::make_shared<MemoryTransport>();
    t->data = pattern(3 * 1024 * 1024 + 17);
    ByteStream s(t, "http://server/file.mkv", {{"Authorization", "x"}});
    REQUIRE(s.open());
    CHECK(s.size() == static_cast<long long>(t->data.size()));
    CHECK(readN(s, 1000) == t->data.substr(0, 1000));
    CHECK(t->opens == 1);

    // A short hop forward reads through on the same connection.
    REQUIRE(s.seek(200000));
    CHECK(readN(s, 100) == t->data.substr(200000, 100));
    CHECK(t->opens == 1);

    // A long hop, or going back, reopens at the new place.
    REQUIRE(s.seek(3 * 1024 * 1024));
    CHECK(readN(s, 10) == t->data.substr(3 * 1024 * 1024, 10));
    CHECK(t->opens == 2);
    CHECK(t->offsets.back() == 3 * 1024 * 1024);
    REQUIRE(s.seek(5));
    CHECK(readN(s, 10) == t->data.substr(5, 10));
    CHECK(t->opens == 3);

    // The end, and past it.
    REQUIRE(s.seek(s.size() - 7));
    CHECK(readAll(s) == t->data.substr(t->data.size() - 7));
    CHECK(s.read(nullptr, 0) == 0);
    REQUIRE(s.seek(s.size()));
    char c;
    CHECK(s.read(&c, 1) == 0);
    CHECK_FALSE(s.seek(s.size() + 1));
    CHECK_FALSE(s.seek(-1));
}

TEST_CASE("a dropped connection is picked up where it stopped") {
    auto t = std::make_shared<MemoryTransport>();
    t->data = pattern(1000000);
    t->dropAfter = 300000;
    ByteStream s(t, "http://server/file.flac", {});
    REQUIRE(s.open());
    CHECK(readAll(s, 65536) == t->data);
    CHECK(t->opens == 4);
    CHECK(t->offsets[1] == 300000);
    CHECK(t->offsets[3] == 900000);
}

TEST_CASE("a server that keeps dropping, or won't answer, is an error") {
    auto t = std::make_shared<MemoryTransport>();
    t->data = pattern(100000);
    t->failOpens = 1;
    ByteStream s(t, "http://server/a", {});
    CHECK_FALSE(s.open());
    CHECK(s.error() == "Connection refused");

    // The next read retries.
    CHECK(readN(s, 10) == t->data.substr(0, 10));

    // Going back into what was just read comes from memory: no new connection needed.
    t->failOpens = 100;
    REQUIRE(s.seek(5));
    char buf[10];
    CHECK(s.read(buf, 10) == 5);
    CHECK(std::string(buf, 5) == t->data.substr(5, 5));

    // Anywhere else needs a new connection, and none comes.
    s.reset();
    REQUIRE(s.seek(50000));
    CHECK(s.read(buf, 10) == -1);
    CHECK(s.error() == "Connection refused");
}

TEST_CASE("a server that ignores Range is read through") {
    auto t = std::make_shared<MemoryTransport>();
    t->data = pattern(2 * 1024 * 1024);
    t->ignoreRange = true;
    ByteStream s(t, "http://server/old", {});
    REQUIRE(s.open());
    REQUIRE(s.seek(1500000));
    CHECK(readN(s, 100) == t->data.substr(1500000, 100));
    REQUIRE(s.seek(10));
    CHECK(readN(s, 100) == t->data.substr(10, 100));
    CHECK(s.size() == static_cast<long long>(t->data.size()));
}

TEST_CASE("stopping a stream") {
    auto t = std::make_shared<MemoryTransport>();
    t->data = pattern(10000);
    ByteStream s(t, "http://server/a", {});
    REQUIRE(s.open());
    s.cancel();
    char buf[10];
    CHECK(s.read(buf, 10) == -1);
    s.reset();
    CHECK(readN(s, 10) == t->data.substr(0, 10));
}

TEST_CASE("files on this computer") {
    const auto path = std::filesystem::temp_directory_path() / "finstack stream test ü.bin";
    const std::string data = pattern(700000);
    {
        std::ofstream out(path, std::ios::binary);
        out.write(data.data(), static_cast<std::streamsize>(data.size()));
    }
    std::string url = "file://";
    for (char c : path.generic_string()) {
        if (c == ' ') url += "%20";
        else url += c;
    }
    if (url[7] != '/') url.insert(7, "/");
    auto t = std::shared_ptr<StreamTransport>(makeBuiltinStreamTransport());
    {
        // Closed before the file is deleted: Windows won't delete a file that's open.
        ByteStream s(t, url, {});
        REQUIRE(s.open());
        CHECK(s.size() == 700000);
        REQUIRE(s.seek(650000));
        CHECK(readAll(s) == data.substr(650000));
        REQUIRE(s.seek(1));
        CHECK(readN(s, 5) == data.substr(1, 5));
    }

    ByteStream missing(t, "file:///no/such/file.mkv", {});
    CHECK_FALSE(missing.open());
    CHECK(missing.error().find("/no/such/file.mkv") != std::string::npos);
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
}

TEST_CASE("the whole file in the background: seeks are read from memory") {
    auto t = std::make_shared<MemoryTransport>();
    t->data = pattern(3 * 1024 * 1024 + 17);
    ByteStream s(t, "http://server/song.flac", {});
    REQUIRE(s.open());
    s.fetchWhole(64LL * 1024 * 1024);
    // Reading straight away works while it comes down.
    CHECK(readN(s, 5000) == t->data.substr(0, 5000));
    for (int i = 0; i < 200 && s.fetched() < s.size(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    REQUIRE(s.fetched() == s.size());
    // Anywhere, back and forth, without asking the server again.
    for (long long at : {3LL * 1024 * 1024, 5LL, 1234567LL, static_cast<long long>(t->data.size()) - 3}) {
        REQUIRE(s.seek(at));
        CHECK(readN(s, 3) == t->data.substr(static_cast<size_t>(at), 3));
    }
    CHECK(t->opens == 1);
    REQUIRE(s.seek(0));
    CHECK(readAll(s) == t->data);

    // Too big for memory: it reads over the network as before.
    ByteStream big(t, "http://server/song.flac", {});
    REQUIRE(big.open());
    big.fetchWhole(1024);
    CHECK(big.fetched() == 0);
    CHECK(readN(big, 10) == t->data.substr(0, 10));
}

TEST_CASE("the whole file keeps coming after dropped connections") {
    auto t = std::make_shared<MemoryTransport>();
    t->data = pattern(2 * 1024 * 1024 + 5);
    t->dropAfter = 700 * 1024;
    ByteStream s(t, "http://server/song.flac", {});
    REQUIRE(s.open());
    s.fetchWhole(64LL * 1024 * 1024);
    CHECK(readAll(s) == t->data);
    for (int i = 0; i < 200 && s.fetched() < s.size(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(s.fetched() == s.size());
}
