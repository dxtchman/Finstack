// finstack.h: the C interface over finstack::Core.
#include "finstack/finstack.h"

#include <cstdlib>
#include <cstring>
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

} // extern "C"
