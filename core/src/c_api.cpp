// finstack.h: the C interface over finstack::Core.
#include "finstack/finstack.h"

#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>

#include "finstack/core.hpp"
#include "finstack/error.hpp"
#include "finstack/log.hpp"
#include "finstack/version.hpp"

struct fs_core {
    std::unique_ptr<finstack::Core> core;
};

struct fs_http_reply {
    finstack::HttpResponse response;
    bool answered = false;
};

struct fs_secret_reply {
    std::optional<std::string> value;
};

struct fs_socket {
    std::mutex mutex;  // one event at a time
    finstack::SocketHandler handler;
};

struct fs_stream_reply {
    int status = 0;
    finstack::Headers headers;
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

class CallbackTransport : public finstack::HttpTransport {
public:
    CallbackTransport(fs_http_fn fn, void* user) : fn_(fn), user_(user) {}

    finstack::HttpResponse send(const finstack::HttpRequest& request) override {
        const std::string headers = finstack::joinHeaderLines(request.headers);
        fs_http_request req{};
        req.method = request.method.c_str();
        req.url = request.url.c_str();
        req.headers = headers.c_str();
        req.body = request.body.empty() ? nullptr : request.body.data();
        req.body_len = request.body.size();
        req.timeout_ms = request.timeoutMs;

        fs_http_reply reply;
        fn_(user_, &req, &reply);
        if (!reply.answered && reply.response.error.empty()) reply.response.error = "the app's HTTP gave no reply";
        return std::move(reply.response);
    }

private:
    fs_http_fn fn_;
    void* user_;
};

class CallbackSecretStore : public finstack::SecretStore {
public:
    explicit CallbackSecretStore(const fs_secret_store& s) : s_(s) {}

    std::optional<std::string> get(const std::string& key) override {
        fs_secret_reply reply;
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
    fs_secret_store s_;
};

// A read opened by the host.
class CallbackSource : public finstack::ByteSource {
public:
    CallbackSource(const fs_stream_host& h, void* handle) : h_(h), handle_(handle) {}
    ~CallbackSource() override {
        if (h_.close) h_.close(h_.user, handle_);
    }
    long long read(void* buf, size_t n) override { return h_.read ? h_.read(h_.user, handle_, buf, n) : -1; }
    void cancel() override {
        if (h_.cancel) h_.cancel(h_.user, handle_);
    }

private:
    fs_stream_host h_;
    void* handle_;
};

class CallbackStreams : public finstack::StreamTransport {
public:
    explicit CallbackStreams(const fs_stream_host& h) : h_(h) {}

    finstack::StreamOpen open(const std::string& url, const finstack::Headers& headers, long long offset,
                              int timeoutMs) override {
        finstack::StreamOpen o;
        const std::string lines = finstack::joinHeaderLines(headers);
        fs_stream_reply reply;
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
    fs_stream_host h_;
};

// A WebSocket opened by the host. Closing it (the destructor) waits for the host's close(), after which the host
// tells nothing more, so the core's side (fs_socket) can go.
class CallbackSocket : public finstack::Socket {
public:
    CallbackSocket(const fs_socket_host& h, void* handle, std::unique_ptr<fs_socket> socket)
        : h_(h), handle_(handle), socket_(std::move(socket)) {}
    ~CallbackSocket() override {
        if (h_.close) h_.close(h_.user, handle_);
    }
    bool send(const std::string& text) override { return h_.send && h_.send(h_.user, handle_, text.c_str()) != 0; }

private:
    fs_socket_host h_;
    void* handle_;
    std::unique_ptr<fs_socket> socket_;
};

class CallbackSockets : public finstack::SocketTransport {
public:
    explicit CallbackSockets(const fs_socket_host& h) : h_(h) {}

    std::unique_ptr<finstack::Socket> open(const std::string& url, const finstack::Headers& headers,
                                           finstack::SocketHandler handler) override {
        if (!h_.open) return nullptr;
        auto socket = std::make_unique<fs_socket>();
        socket->handler = std::move(handler);
        const std::string lines = finstack::joinHeaderLines(headers);
        void* handle = h_.open(h_.user, url.c_str(), lines.c_str(), socket.get());
        if (!handle) return nullptr;
        return std::make_unique<CallbackSocket>(h_, handle, std::move(socket));
    }

private:
    fs_socket_host h_;
};

} // namespace

extern "C" {

const char* fs_version(void) { return FINSTACK_VERSION; }

void fs_string_free(char* s) { std::free(s); }

void fs_set_log_sink(fs_log_fn fn, void* user) { finstack::log::setSink(fn, user); }

void fs_set_log_level(int min_level) {
    if (min_level < FS_LOG_DEBUG) min_level = FS_LOG_DEBUG;
    if (min_level > FS_LOG_ERROR) min_level = FS_LOG_ERROR;
    finstack::log::setLevel(static_cast<finstack::log::Level>(min_level));
}

fs_core* fs_core_create(const char* config_json, char** error_out) {
    if (error_out) *error_out = nullptr;
    try {
        finstack::Json cfg = finstack::Json::parse(config_json ? config_json : "{}");
        auto* c = new fs_core;
        c->core = std::make_unique<finstack::Core>(finstack::CoreConfig::fromJson(cfg));
        return c;
    } catch (const std::exception& e) {
        if (error_out) *error_out = dupString(e.what());
        return nullptr;
    }
}

void fs_core_destroy(fs_core* core) { delete core; }

char* fs_core_call(fs_core* core, const char* method, const char* params_json) {
    if (!core || !method)
        return dupString(R"({"ok":false,"error":{"code":"invalid_argument","message":"No core or command"}})");
    return dupString(core->core->callText(method, params_json ? params_json : ""));
}

void fs_http_reply_set(fs_http_reply* reply, int status, const char* headers, const char* body, size_t body_len) {
    if (!reply) return;
    reply->answered = true;
    reply->response.status = status;
    reply->response.headers = finstack::splitHeaderLines(headers ? headers : "");
    reply->response.body = body ? std::string(body, body_len) : std::string();
    reply->response.error.clear();
}

void fs_http_reply_fail(fs_http_reply* reply, const char* error) {
    if (!reply) return;
    reply->answered = false;
    reply->response.status = 0;
    reply->response.error = error && *error ? error : "network error";
}

void fs_core_set_http(fs_core* core, fs_http_fn fn, void* user) {
    if (!core) return;
    core->core->setHttp(fn ? std::make_unique<CallbackTransport>(fn, user) : finstack::makeBuiltinTransport());
}

void fs_secret_reply_set(fs_secret_reply* reply, const char* value) {
    if (reply && value) reply->value = std::string(value);
}

void fs_core_set_secrets(fs_core* core, const fs_secret_store* store) {
    if (!core) return;
    if (store)
        core->core->setSecrets(std::make_unique<CallbackSecretStore>(*store));
    else
        core->core->setSecrets(std::make_unique<finstack::DatabaseSecretStore>(core->core->database()));
}

void fs_stream_reply_set(fs_stream_reply* reply, int status, const char* headers, void* handle) {
    if (!reply) return;
    reply->answered = true;
    reply->status = status;
    reply->headers = finstack::splitHeaderLines(headers ? headers : "");
    reply->handle = handle;
}

void fs_stream_reply_fail(fs_stream_reply* reply, const char* error) {
    if (!reply) return;
    reply->answered = false;
    reply->error = error && *error ? error : "network error";
}

void fs_core_set_streams(fs_core* core, const fs_stream_host* host) {
    if (!core) return;
    core->core->setStreams(host ? std::make_unique<CallbackStreams>(*host) : nullptr);
}

void fs_socket_event(fs_socket* socket, int kind, const char* text) {
    if (!socket) return;
    const auto event = kind == FS_SOCKET_OPEN ? finstack::SocketEvent::Open
                       : kind == FS_SOCKET_TEXT ? finstack::SocketEvent::Text
                                                : finstack::SocketEvent::Closed;
    std::lock_guard<std::mutex> lock(socket->mutex);
    if (socket->handler) socket->handler(event, text ? text : "");
}

void fs_core_set_sockets(fs_core* core, const fs_socket_host* host) {
    if (!core) return;
    core->core->setSockets(host ? std::make_unique<CallbackSockets>(*host) : nullptr);
}

void fs_core_video_window(fs_core* core, int64_t window, int width, int height) {
    if (!core) return;
    try {
        core->core->setVideoWindow(window, width, height);
    } catch (const std::exception& e) {
        finstack::log::warn("video", std::string("Couldn't set the video window: ") + e.what());
    }
}

void fs_core_set_event_sink(fs_core* core, fs_event_fn fn, void* user) {
    if (!core) return;
    if (!fn) {
        core->core->setEventSink(nullptr);
        return;
    }
    core->core->setEventSink(
        [fn, user](const std::string& type, const std::string& json) { fn(user, type.c_str(), json.c_str()); });
}

} // extern "C"
