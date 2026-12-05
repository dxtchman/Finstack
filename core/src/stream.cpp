// Seekable reads over the host's (or the built-in) ranged GETs, and the built-in transport.
#include "finstack/stream.hpp"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <vector>
#include <chrono>

#include "finstack/log.hpp"

namespace finstack {
namespace {

const char* kTag = "stream";
constexpr long long kSkipAhead = 512 * 1024;  // hops forward shorter than this read through instead of reopening
constexpr size_t kHistory = 4 * 1024 * 1024;   // the last bytes read are kept: a hop back is read from memory
constexpr int kRetries = 2;                   // reopens after a dropped connection
constexpr int kOpenTimeoutMs = 20000;

long long parseNumber(const std::string& s) {
    if (s.empty()) return -1;
    long long v = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return -1;
        if (v > (1LL << 52)) return -1;
        v = v * 10 + (c - '0');
    }
    return v;
}

std::string headerValue(const Headers& headers, const char* name) {
    HttpResponse r;
    r.headers = headers;
    return r.header(name);
}

} // namespace

long long streamTotalSize(int status, const Headers& headers, long long offset) {
    if (status == 206) {
        const std::string range = headerValue(headers, "Content-Range");
        const auto slash = range.rfind('/');
        if (slash != std::string::npos) return parseNumber(range.substr(slash + 1));
        return -1;
    }
    const long long length = parseNumber(headerValue(headers, "Content-Length"));
    if (length < 0) return -1;
    // A 200 is the whole file, whatever was asked.
    return status == 200 ? length : offset + length;
}

// ---------------------------------------------------------------- ByteStream

ByteStream::ByteStream(std::shared_ptr<StreamTransport> transport, std::string url, Headers headers)
    : transport_(std::move(transport)), url_(std::move(url)), headers_(std::move(headers)) {}

ByteStream::~ByteStream() {
    {
        std::lock_guard<std::mutex> lock(fillMutex_);
        fillStop_ = true;
        if (fillSource_) fillSource_->cancel();
    }
    fillCv_.notify_all();
    if (filler_.joinable()) filler_.join();
    std::unique_ptr<ByteSource> old;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        old = std::move(source_);
    }
}

void ByteStream::fetchWhole(long long maxBytes) {
    std::unique_ptr<ByteSource> source;
    long long at = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (wholeMode_ || size_ <= 0 || size_ > maxBytes || rangeIgnored_ || !source_ || sourceAt_ < 0) return;
        // Only from the very start, before anything was read past what the history holds.
        if (sourceAt_ != static_cast<long long>(history_.size()) || histStart_ != 0) return;
        whole_.resize(static_cast<size_t>(size_));
        std::memcpy(whole_.data(), history_.data(), history_.size());
        at = sourceAt_;
        filled_ = at;
        source = std::move(source_);
        sourceAt_ = -1;
        wholeMode_ = true;
    }
    filler_ = std::thread([this, s = std::move(source), at]() mutable { fillLoop(std::move(s), at); });
}

void ByteStream::fillLoop(std::unique_ptr<ByteSource> source, long long at) {
    int retries = 4;
    std::vector<char> buf(256 * 1024);
    while (!fillStop_ && at < size_) {
        if (!source) {
            // The connection dropped: carry on from where it stopped.
            if (retries-- <= 0) break;
            Headers headers = headers_;
            headers.emplace_back("Range", "bytes=" + std::to_string(at) + "-");
            StreamOpen o = transport_->open(url_, headers, at, kOpenTimeoutMs);
            if (o.status != 206 || !o.source) break;
            source = std::move(o.source);
        }
        {
            std::lock_guard<std::mutex> lock(fillMutex_);
            if (fillStop_) break;
            fillSource_ = source.get();
        }
        const size_t want = static_cast<size_t>(std::min<long long>(static_cast<long long>(buf.size()), size_ - at));
        const long long got = source->read(buf.data(), want);
        {
            std::lock_guard<std::mutex> lock(fillMutex_);
            fillSource_ = nullptr;
        }
        if (got <= 0) {
            source.reset();
            continue;
        }
        std::memcpy(whole_.data() + at, buf.data(), static_cast<size_t>(got));
        at += got;
        {
            std::lock_guard<std::mutex> lock(fillMutex_);
            filled_.store(at);
        }
        fillCv_.notify_all();
    }
    {
        std::lock_guard<std::mutex> lock(fillMutex_);
        fillDone_ = true;
        fillFailed_ = at < size_;
    }
    fillCv_.notify_all();
    if (at >= size_) log::debug(kTag, "Whole file here: " + std::to_string(size_) + " bytes");
}

// From the whole file when position_ is there (or about to be): true with got set; false to read over the network.
bool ByteStream::readWhole(void* buf, size_t n, long long& got) {
    if (!wholeMode_) return false;
    constexpr long long kWaitAhead = 2 * 1024 * 1024;  // closer than this to what's arrived: wait for it
    std::unique_lock<std::mutex> lock(fillMutex_);
    while (true) {
        const long long have = filled_.load();
        if (position_ < have) {
            const size_t take = static_cast<size_t>(std::min<long long>(static_cast<long long>(n), have - position_));
            lock.unlock();
            std::memcpy(buf, whole_.data() + position_, take);
            position_ += static_cast<long long>(take);
            got = static_cast<long long>(take);
            return true;
        }
        if (position_ >= size_) {
            got = 0;
            return true;
        }
        if (fillDone_ || cancelled_ || position_ - have > kWaitAhead) return false;
        fillCv_.wait_for(lock, std::chrono::milliseconds(200));
    }
}

void ByteStream::setError(const std::string& e) {
    std::lock_guard<std::mutex> lock(mutex_);
    error_ = e;
}

std::string ByteStream::error() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return error_;
}

bool ByteStream::open() {
    position_ = 0;
    return reopen(0);
}

bool ByteStream::reopen(long long offset) {
    {
        std::unique_ptr<ByteSource> old;
        std::lock_guard<std::mutex> lock(mutex_);
        old = std::move(source_);
        sourceAt_ = -1;
    }
    if (cancelled_) {
        setError("Stopped");
        return false;
    }
    Headers headers = headers_;
    if (offset > 0) headers.emplace_back("Range", "bytes=" + std::to_string(offset) + "-");
    StreamOpen o = transport_->open(url_, headers, offset, kOpenTimeoutMs);
    if (o.status == 0) {
        setError(o.error.empty() ? "No answer from the server" : o.error);
        return false;
    }
    if (o.status == 416) {
        // Asked from the end: nothing more to read.
        if (size_ < 0) size_ = offset;
        return true;
    }
    if ((o.status != 200 && o.status != 206) || !o.source) {
        setError(o.error.empty() ? "The server answered " + std::to_string(o.status) + " for the file" : o.error);
        return false;
    }
    const long long total = streamTotalSize(o.status, o.headers, offset);
    if (total >= 0) size_ = total;
    std::lock_guard<std::mutex> lock(mutex_);
    source_ = std::move(o.source);
    // A server that ignores Range sends the file from its start; it has to be read through to the offset.
    sourceAt_ = o.status == 206 ? offset : 0;
    if (o.status == 200 && offset > 0) {
        rangeIgnored_ = true;
        log::debug(kTag, "Server ignored the range; reading through to " + std::to_string(offset));
    }
    return true;
}

long long ByteStream::read(void* buf, size_t n) {
    if (n == 0) return 0;
    if (cancelled_) {
        setError("Stopped");
        return -1;
    }
    // The whole file coming down in the background: what's here is read from memory.
    if (long long got = 0; readWhole(buf, n, got)) return got;
    // A hop back into what was just read (a decoder looking around while it seeks): no new request.
    const long long histEnd = histStart_ + static_cast<long long>(history_.size());
    if (position_ >= histStart_ && position_ < histEnd && position_ != sourceAt_) {
        const size_t from = static_cast<size_t>(position_ - histStart_);
        const size_t take = std::min(n, history_.size() - from);
        std::memcpy(buf, history_.data() + from, take);
        position_ += static_cast<long long>(take);
        return static_cast<long long>(take);
    }
    std::vector<char> scratch;
    int retries = kRetries;
    while (true) {
        if (cancelled_) {
            setError("Stopped");
            return -1;
        }
        if (size_ >= 0 && position_ >= size_) return 0;

        // Get a source that delivers position_ next: reuse, read through a short hop, or reopen.
        const bool usable = source_ && sourceAt_ >= 0 && sourceAt_ <= position_ &&
                            (position_ - sourceAt_ <= kSkipAhead || rangeIgnored_);
        if (!usable) {
            if (!reopen(position_)) {
                if (retries-- > 0 && !cancelled_) continue;
                return -1;
            }
            if (size_ >= 0 && position_ >= size_) return 0;
            if (!source_) return 0;  // 416
        }
        while (sourceAt_ < position_) {
            if (scratch.empty()) scratch.resize(64 * 1024);
            const size_t want = static_cast<size_t>(std::min<long long>(position_ - sourceAt_,
                                                                        static_cast<long long>(scratch.size())));
            const long long got = source_->read(scratch.data(), want);
            if (got <= 0) break;
            sourceAt_ += got;
        }
        if (sourceAt_ != position_) {
            // The skip ran into the end or a failure: start over at position_.
            std::lock_guard<std::mutex> lock(mutex_);
            source_.reset();
            sourceAt_ = -1;
            if (retries-- > 0) continue;
            error_ = "The connection dropped";
            return -1;
        }

        const long long got = source_->read(buf, n);
        if (got > 0) {
            // Kept for hops back: appended when it follows on, started afresh when it doesn't.
            if (position_ != histStart_ + static_cast<long long>(history_.size())) {
                history_.clear();
                histStart_ = position_;
            }
            history_.append(static_cast<const char*>(buf), static_cast<size_t>(got));
            if (history_.size() > kHistory + kHistory / 4) {
                const size_t drop = history_.size() - kHistory;
                history_.erase(0, drop);
                histStart_ += static_cast<long long>(drop);
            }
            position_ += got;
            sourceAt_ += got;
            return got;
        }
        if (got == 0 && (size_ < 0 || position_ >= size_)) return 0;
        // Ended early or failed: the connection dropped. Reopen where it stopped.
        if (cancelled_) {
            setError("Stopped");
            return -1;
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            source_.reset();
            sourceAt_ = -1;
        }
        if (retries-- <= 0) {
            setError("The connection dropped");
            return -1;
        }
        log::info(kTag, "Connection dropped at " + std::to_string(position_) + "; reconnecting");
    }
}

bool ByteStream::seek(long long offset) {
    if (offset < 0 || (size_ >= 0 && offset > size_)) return false;
    position_ = offset;
    return true;
}

void ByteStream::cancel() {
    cancelled_ = true;
    fillCv_.notify_all();
    std::lock_guard<std::mutex> lock(mutex_);
    if (source_) source_->cancel();
}

void ByteStream::reset() {
    cancelled_ = false;
    std::lock_guard<std::mutex> lock(mutex_);
    source_.reset();
    sourceAt_ = -1;
    error_.clear();
}

// ---------------------------------------------------------------- files

namespace {

class FileSource : public ByteSource {
public:
    explicit FileSource(std::FILE* f) : f_(f) {}
    ~FileSource() override { std::fclose(f_); }
    long long read(void* buf, size_t n) override {
        if (cancelled_) return -1;
        const size_t got = std::fread(buf, 1, n, f_);
        if (got == 0 && std::ferror(f_)) return -1;
        return static_cast<long long>(got);
    }
    void cancel() override { cancelled_ = true; }

private:
    std::FILE* f_;
    std::atomic<bool> cancelled_{false};
};

int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// "file:///home/a/b%20c.mkv" → "/home/a/b c.mkv"; "file:///C:/x" → "C:/x".
std::string pathFromFileUrl(const std::string& url) {
    std::string p = url.substr(7);
    if (p.size() >= 3 && p[0] == '/' && p[2] == ':') p.erase(0, 1);
    std::string out;
    for (size_t i = 0; i < p.size(); ++i) {
        if (p[i] == '%' && i + 2 < p.size() && hexValue(p[i + 1]) >= 0 && hexValue(p[i + 2]) >= 0) {
            out += static_cast<char>(hexValue(p[i + 1]) * 16 + hexValue(p[i + 2]));
            i += 2;
        } else {
            out += p[i];
        }
    }
    return out;
}

StreamOpen openFile(const std::string& url, long long offset) {
    StreamOpen o;
    const std::string path = pathFromFileUrl(url);
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) {
        // A missing file is an answer (404), not a lost connection.
        o.status = 404;
        o.error = path + ": " + std::strerror(errno);
        return o;
    }
    std::fseek(f, 0, SEEK_END);
    const long long size = std::ftell(f);
    if (offset > 0 && offset >= size) {
        std::fclose(f);
        o.status = 416;
        return o;
    }
    std::fseek(f, static_cast<long>(offset), SEEK_SET);
    o.status = offset > 0 ? 206 : 200;
    o.headers.emplace_back("Content-Length", std::to_string(size - offset));
    if (offset > 0)
        o.headers.emplace_back("Content-Range",
                               "bytes " + std::to_string(offset) + "-" + std::to_string(size - 1) + "/" +
                                   std::to_string(size));
    o.source = std::make_unique<FileSource>(f);
    return o;
}

} // namespace
} // namespace finstack

// ---------------------------------------------------------------- HTTP, on desktops

#ifdef FINSTACK_HAS_HTTPLIB

#ifndef CPPHTTPLIB_OPENSSL_SUPPORT
#define CPPHTTPLIB_OPENSSL_SUPPORT
#endif
#include <httplib.h>

#include <condition_variable>
#include <thread>

#include "ca_bundle.hpp"
#include "finstack/url.hpp"

namespace finstack {
namespace {

// cpp-httplib pushes the body through a callback; this turns that into blocking reads. A worker thread runs
// the GET and fills a buffer of at most kBuffer bytes; read() drains it.
class HttplibSource : public ByteSource {
public:
    static constexpr size_t kBuffer = 2 * 1024 * 1024;

    StreamOpen start(const std::string& url, const Headers& headers, int timeoutMs) {
        StreamOpen o;
        auto u = Url::parse(url);
        if (!u) {
            o.error = "Not a valid address: " + url;
            return o;
        }
        httplib::Headers h;
        for (const auto& [k, v] : headers) h.emplace(k, v);
        const std::string origin = u->origin();
        const std::string path = u->path;
        const int seconds = std::max(1, timeoutMs / 1000);
        worker_ = std::thread([this, origin, path, h, seconds] {
            httplib::Client client(origin);
            client.set_connection_timeout(std::min(seconds, 10), 0);
            client.set_read_timeout(seconds, 0);
            client.set_follow_location(true);
            client.enable_server_certificate_verification(true);
            if (const auto& ca = caBundleFile(); !ca.empty()) client.set_ca_cert_path(ca);
            auto res = client.Get(
                path, h,
                [this](const httplib::Response& r) {
                    std::lock_guard<std::mutex> lock(m_);
                    status_ = r.status;
                    for (const auto& [k, v] : r.headers) headers_.emplace_back(k, v);
                    started_ = true;
                    cv_.notify_all();
                    return !cancelled_;
                },
                [this](const char* data, size_t len) {
                    std::unique_lock<std::mutex> lock(m_);
                    cv_.wait(lock, [&] { return cancelled_ || buffer_.size() - head_ < kBuffer; });
                    if (cancelled_) return false;
                    if (head_ > 0 && head_ == buffer_.size()) {
                        buffer_.clear();
                        head_ = 0;
                    }
                    buffer_.append(data, len);
                    cv_.notify_all();
                    return true;
                });
            std::lock_guard<std::mutex> lock(m_);
            if (!res && !started_) error_ = httplib::to_string(res.error());
            failed_ = !res && !cancelled_;
            done_ = true;
            cv_.notify_all();
        });
        std::unique_lock<std::mutex> lock(m_);
        cv_.wait(lock, [&] { return started_ || done_; });
        o.status = status_;
        o.headers = headers_;
        o.error = error_;
        return o;
    }

    ~HttplibSource() override {
        cancel();
        if (worker_.joinable()) worker_.join();
    }

    long long read(void* buf, size_t n) override {
        std::unique_lock<std::mutex> lock(m_);
        cv_.wait(lock, [&] { return cancelled_ || done_ || head_ < buffer_.size(); });
        if (cancelled_) return -1;
        const size_t avail = buffer_.size() - head_;
        if (avail == 0) return failed_ ? -1 : 0;
        const size_t take = std::min(n, avail);
        std::memcpy(buf, buffer_.data() + head_, take);
        head_ += take;
        if (head_ > kBuffer / 2) {
            buffer_.erase(0, head_);
            head_ = 0;
        }
        cv_.notify_all();
        return static_cast<long long>(take);
    }

    void cancel() override {
        std::lock_guard<std::mutex> lock(m_);
        cancelled_ = true;
        cv_.notify_all();
    }

private:
    std::thread worker_;
    std::mutex m_;
    std::condition_variable cv_;
    std::string buffer_;
    size_t head_ = 0;
    int status_ = 0;
    Headers headers_;
    std::string error_;
    bool started_ = false, done_ = false, failed_ = false, cancelled_ = false;
};

} // namespace
} // namespace finstack
#endif

namespace finstack {
namespace {

class BuiltinStreamTransport : public StreamTransport {
public:
    StreamOpen open(const std::string& url, const Headers& headers, long long offset, int timeoutMs) override {
        if (url.rfind("file://", 0) == 0) return openFile(url, offset);
#ifdef FINSTACK_HAS_HTTPLIB
        auto source = std::make_unique<HttplibSource>();
        StreamOpen o = source->start(url, headers, timeoutMs);
        if (o.status != 0) o.source = std::move(source);
        return o;
#else
        StreamOpen o;
        o.error = "This build can only read files";
        return o;
#endif
    }
};

} // namespace

std::unique_ptr<StreamTransport> makeBuiltinStreamTransport() { return std::make_unique<BuiltinStreamTransport>(); }

} // namespace finstack
