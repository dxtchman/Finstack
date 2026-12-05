#pragma once

// Reading media files for the players. The players (libmpv for video, Sonica for music) read through these
// instead of opening URLs themselves, so on phones every byte comes through the platform's own HTTP (its
// certificates, proxies and network rules), and FFmpeg needs no network or TLS code of its own.
#include <atomic>
#include <memory>
#include <mutex>
#include <string>

#include "finstack/http.hpp"

namespace finstack {

// One read of a file from some offset onwards. Reads block until data arrives.
class ByteSource {
public:
    virtual ~ByteSource() = default;
    // Up to n bytes: the count, 0 at the end, -1 on failure.
    virtual long long read(void* buf, size_t n) = 0;
    // From another thread: makes a read in progress fail soon, and later ones fail at once.
    virtual void cancel() {}
};

struct StreamOpen {
    int status = 0;          // the HTTP status (200 or 206 when it worked; 0 when there was no answer)
    Headers headers;         // the response's headers (Content-Range and Content-Length matter)
    std::string error;       // why it failed
    std::unique_ptr<ByteSource> source;
};

// Opens reads: the host's (finstack.h), or the built-in one on desktops. Safe to call from several threads.
class StreamTransport {
public:
    virtual ~StreamTransport() = default;
    // A GET of url with "Range: bytes=offset-" when offset > 0.
    virtual StreamOpen open(const std::string& url, const Headers& headers, long long offset, int timeoutMs) = 0;
};

// The built-in transport: file:// paths always, http(s):// on builds with the desktop HTTP client.
std::unique_ptr<StreamTransport> makeBuiltinStreamTransport();

// The whole file's size from a response to a read at offset: Content-Range's total ("bytes 100-199/5000" →
// 5000) on a 206, offset + Content-Length otherwise; -1 when it can't be told.
long long streamTotalSize(int status, const Headers& headers, long long offset);

// A file as the players see it: read in order, seek anywhere. Seeking reopens the read at the new offset
// (short hops forward just skip ahead); a dropped connection is reopened where it stopped.
class ByteStream {
public:
    ByteStream(std::shared_ptr<StreamTransport> transport, std::string url, Headers headers);
    ~ByteStream();
    ByteStream(const ByteStream&) = delete;
    ByteStream& operator=(const ByteStream&) = delete;

    // Opens it at the start. False, with error() saying why, when the server wouldn't give it.
    bool open();
    long long size() const { return size_; }
    long long position() const { return position_; }
    // Up to n bytes: the count, 0 at the end, -1 on failure (error() says why).
    long long read(void* buf, size_t n);
    // False when the offset is outside the file.
    bool seek(long long offset);
    // From another thread: stops a read in progress; later reads fail until reset().
    void cancel();
    void reset();
    std::string error() const;
    const std::string& url() const { return url_; }

private:
    std::string history_;      // the last bytes read (up to 4 MB), from histStart_
    long long histStart_ = 0;
    bool reopen(long long offset);
    void setError(const std::string& e);

    std::shared_ptr<StreamTransport> transport_;
    std::string url_;
    Headers headers_;
    long long size_ = -1;
    long long position_ = 0;
    long long sourceAt_ = -1;  // where the open source will deliver its next byte (-1: none open)
    bool rangeIgnored_ = false;  // the server sends whole files only: every seek reads through
    std::unique_ptr<ByteSource> source_;
    std::atomic<bool> cancelled_{false};
    mutable std::mutex mutex_;  // guards source_ against cancel() and error_
    std::string error_;
};

} // namespace finstack
