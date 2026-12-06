// firefin.h: the C interface over firefin::Core.
#include "firefin/firefin.h"

#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>

#include "firefin/core.hpp"
#include "firefin/error.hpp"
#include "firefin/log.hpp"
#include "firefin/version.hpp"

struct ff_core {
    std::unique_ptr<firefin::Core> core;
};

struct ff_http_reply {
    firefin::HttpResponse response;
    bool answered = false;
};

struct ff_secret_reply {
    std::optional<std::string> value;
};

struct ff_socket {
    std::mutex mutex;  // one event at a time
    firefin::SocketHandler handler;
};

struct ff_stream_reply {
    int status = 0;
    firefin::Headers headers;
    std::string error;
    void* handle = nullptr;
    bool answered = false;
};

namespace {

char* dupString(const std::string& s) {
    char* out = static_cast<char*>(std::malloc(s.size() + 1));
    if (!out) return nullptr;
    std::memcpy(out, s.data(), s.size());
    out[s.size()] = '\0';
    return out;
}

class CallbackTransport : public firefin::HttpTransport {
public:
    CallbackTransport(ff_http_fn fn, void* user) : fn_(fn), user_(user) {}

    firefin::HttpResponse send(const firefin::HttpRequest& request) override {
        const std::string headers = firefin::joinHeaderLines(request.headers);
        ff_http_request req{};
        req.method = request.method.c_str();
        req.url = request.url.c_str();
        req.headers = headers.c_str();
        req.body = request.body.empty() ? nullptr : request.body.data();
        req.body_len = request.body.size();
        req.timeout_ms = request.timeoutMs;

        ff_http_reply reply;
        fn_(user_, &req, &reply);
        if (!reply.answered && reply.response.error.empty()) reply.response.error = "the app's HTTP gave no reply";
        return std::move(reply.response);
    }

private:
    ff_http_fn fn_;
    void* user_;
};

class CallbackSecretStore : public firefin::SecretStore {
public:
    explicit CallbackSecretStore(const ff_secret_store& s) : s_(s) {}

    std::optional<std::string> get(const std::string& key) override {
        ff_secret_reply reply;
        if (s_.get) s_.get(s_.user, key.c_str(), &reply);
        return reply.value;
    }
    void put(const std::string& key, const std::string& value) override {
        if (s_.put) s_.put(s_.user, key.c_str(), value.c_str());
    }
    void remove(const std::string& key) override {
        if (s_.remove) s_.remove(s_.user, key.c_str());
    }

private:
    ff_secret_store s_;
};

// A read opened by the host.
class CallbackSource : public firefin::ByteSource {
public:
    CallbackSource(const ff_stream_host& h, void* handle) : h_(h), handle_(handle) {}
    ~CallbackSource() override {
        if (h_.close) h_.close(h_.user, handle_);
    }
    long long read(void* buf, size_t n) override { return h_.read ? h_.read(h_.user, handle_, buf, n) : -1; }
    void cancel() override {
        if (h_.cancel) h_.cancel(h_.user, handle_);
    }

private:
    ff_stream_host h_;
    void* handle_;
};

class CallbackStreams : public firefin::StreamTransport {
public:
    explicit CallbackStreams(const ff_stream_host& h) : h_(h) {}

    firefin::StreamOpen open(const std::string& url, const firefin::Headers& headers, long long offset,
                              int timeoutMs) override {
        firefin::StreamOpen o;
        const std::string lines = firefin::joinHeaderLines(headers);
        ff_stream_reply reply;
        if (h_.open) h_.open(h_.user, url.c_str(), lines.c_str(), offset, timeoutMs, &reply);
        if (!reply.answered) {
            o.error = reply.error.empty() ? "the app's HTTP gave no reply" : reply.error;
            return o;
        }
        o.status = reply.status;
        o.headers = std::move(reply.headers);
        if (reply.handle) {
            if (reply.status == 200 || reply.status == 206) {
                o.source = std::make_unique<CallbackSource>(h_, reply.handle);
            } else if (h_.close) {
                h_.close(h_.user, reply.handle);
            }
        }
        return o;
    }

private:
    ff_stream_host h_;
};

// A WebSocket opened by the host. Closing it (the destructor) waits for the host's close(), after which the host
// tells nothing more, so the core's side (ff_socket) can go.
class CallbackSocket : public firefin::Socket {
public:
    CallbackSocket(const ff_socket_host& h, void* handle, std::unique_ptr<ff_socket> socket)
        : h_(h), handle_(handle), socket_(std::move(socket)) {}
    ~CallbackSocket() override {
        if (h_.close) h_.close(h_.user, handle_);
    }
    bool send(const std::string& text) override { return h_.send && h_.send(h_.user, handle_, text.c_str()) != 0; }

private:
    ff_socket_host h_;
    void* handle_;
    std::unique_ptr<ff_socket> socket_;
};

class CallbackSockets : public firefin::SocketTransport {
public:
    explicit CallbackSockets(const ff_socket_host& h) : h_(h) {}

    std::unique_ptr<firefin::Socket> open(const std::string& url, const firefin::Headers& headers,
                                           firefin::SocketHandler handler) override {
        if (!h_.open) return nullptr;
        auto socket = std::make_unique<ff_socket>();
        socket->handler = std::move(handler);
        const std::string lines = firefin::joinHeaderLines(headers);
        void* handle = h_.open(h_.user, url.c_str(), lines.c_str(), socket.get());
        if (!handle) return nullptr;
        return std::make_unique<CallbackSocket>(h_, handle, std::move(socket));
    }

private:
    ff_socket_host h_;
};

} // namespace

extern "C" {

const char* ff_version(void) { return FIREFIN_VERSION; }

void ff_string_free(char* s) { std::free(s); }

void ff_set_log_sink(ff_log_fn fn, void* user) { firefin::log::setSink(fn, user); }

void ff_set_log_level(int min_level) {
    if (min_level < FF_LOG_DEBUG) min_level = FF_LOG_DEBUG;
    if (min_level > FF_LOG_ERROR) min_level = FF_LOG_ERROR;
    firefin::log::setLevel(static_cast<firefin::log::Level>(min_level));
}

ff_core* ff_core_create(const char* config_json, char** error_out) {
    if (error_out) *error_out = nullptr;
    try {
        firefin::Json cfg = firefin::Json::parse(config_json ? config_json : "{}");
        auto* c = new ff_core;
        c->core = std::make_unique<firefin::Core>(firefin::CoreConfig::fromJson(cfg));
        return c;
    } catch (const std::exception& e) {
        if (error_out) *error_out = dupString(e.what());
        return nullptr;
    }
}

void ff_core_destroy(ff_core* core) { delete core; }

char* ff_core_call(ff_core* core, const char* method, const char* params_json) {
    if (!core || !method)
        return dupString(R"({"ok":false,"error":{"code":"invalid_argument","message":"No core or command"}})");
    return dupString(core->core->callText(method, params_json ? params_json : ""));
}

void ff_http_reply_set(ff_http_reply* reply, int status, const char* headers, const char* body, size_t body_len) {
    if (!reply) return;
    reply->answered = true;
    reply->response.status = status;
    reply->response.headers = firefin::splitHeaderLines(headers ? headers : "");
    reply->response.body = body ? std::string(body, body_len) : std::string();
    reply->response.error.clear();
}

void ff_http_reply_fail(ff_http_reply* reply, const char* error) {
    if (!reply) return;
    reply->answered = false;
    reply->response.status = 0;
    reply->response.error = error && *error ? error : "network error";
}

void ff_core_set_http(ff_core* core, ff_http_fn fn, void* user) {
    if (!core) return;
    core->core->setHttp(fn ? std::make_unique<CallbackTransport>(fn, user) : firefin::makeBuiltinTransport());
}

void ff_secret_reply_set(ff_secret_reply* reply, const char* value) {
    if (reply && value) reply->value = std::string(value);
}

void ff_core_set_secrets(ff_core* core, const ff_secret_store* store) {
    if (!core) return;
    if (store)
        core->core->setSecrets(std::make_unique<CallbackSecretStore>(*store));
    else
        core->core->setSecrets(std::make_unique<firefin::DatabaseSecretStore>(core->core->database()));
}

void ff_stream_reply_set(ff_stream_reply* reply, int status, const char* headers, void* handle) {
    if (!reply) return;
    reply->answered = true;
    reply->status = status;
    reply->headers = firefin::splitHeaderLines(headers ? headers : "");
    reply->handle = handle;
}

void ff_stream_reply_fail(ff_stream_reply* reply, const char* error) {
    if (!reply) return;
    reply->answered = false;
    reply->error = error && *error ? error : "network error";
}

void ff_core_set_streams(ff_core* core, const ff_stream_host* host) {
    if (!core) return;
    core->core->setStreams(host ? std::make_unique<CallbackStreams>(*host) : nullptr);
}

void ff_socket_event(ff_socket* socket, int kind, const char* text) {
    if (!socket) return;
    const auto event = kind == FF_SOCKET_OPEN ? firefin::SocketEvent::Open
                       : kind == FF_SOCKET_TEXT ? firefin::SocketEvent::Text
                                                : firefin::SocketEvent::Closed;
    std::lock_guard<std::mutex> lock(socket->mutex);
    if (socket->handler) socket->handler(event, text ? text : "");
}

void ff_core_set_sockets(ff_core* core, const ff_socket_host* host) {
    if (!core) return;
    core->core->setSockets(host ? std::make_unique<CallbackSockets>(*host) : nullptr);
}

void ff_core_video_window(ff_core* core, int64_t window, int width, int height) {
    if (!core) return;
    try {
        core->core->setVideoWindow(window, width, height);
    } catch (const std::exception& e) {
        firefin::log::warn("video", std::string("Couldn't set the video window: ") + e.what());
    }
}

void ff_core_set_event_sink(ff_core* core, ff_event_fn fn, void* user) {
    if (!core) return;
    if (!fn) {
        core->core->setEventSink(nullptr);
        return;
    }
    core->core->setEventSink(
        [fn, user](const std::string& type, const std::string& json) { fn(user, type.c_str(), json.c_str()); });
}

} // extern "C"
