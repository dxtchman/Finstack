#include "firefin/core.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <random>
#include <set>
#include <thread>

#include "firefin/error.hpp"
#include "firefin/log.hpp"
#include "firefin/theme.hpp"
#include "firefin/version.hpp"
#include "connect.hpp"
#include "deck.hpp"
#include "params.hpp"
#include "updates.hpp"
#include "sonica/sonica.h"

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

namespace firefin {
namespace {

const char* kTag = "core";

std::string randomHex(size_t bytes) {
    std::random_device rd;
    std::uniform_int_distribution<int> dist(0, 255);
    static const char* digits = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < bytes; ++i) {
        const int b = dist(rd);
        s += digits[b >> 4];
        s += digits[b & 15];
    }
    return s;
}

// Firefin was called Finstack, and so was its database file: a folder that has only the old file (a desktop's data
// moved over from before the rename) gets it renamed, with its WAL files, so the sign-ins and the library stay.
void renameOldDatabase(const std::filesystem::path& dir, const std::filesystem::path& db) {
    std::error_code ec;
    const std::filesystem::path old = dir / "finstack.db";
    if (std::filesystem::exists(db, ec) || !std::filesystem::exists(old, ec)) return;
    std::filesystem::rename(old, db, ec);
    if (ec) {
        log::warn(kTag, "Couldn't rename finstack.db: " + ec.message());
        return;
    }
    for (const char* suffix : {"-wal", "-shm"}) {
        const std::filesystem::path from = old.string() + suffix;
        if (std::filesystem::exists(from, ec)) std::filesystem::rename(from, db.string() + suffix, ec);
    }
    log::info(kTag, "Renamed finstack.db to " + db.filename().string());
}

long long nowSeconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}

using params::optString;
using params::requireString;

const Json& requireField(const Json& p, const char* key) { return params::required(p, key); }

ServerInfo serverFromJson(const Json& j) {
    ServerInfo s;
    s.kind = serverKindFromId(optString(j, "kind"));
    s.id = optString(j, "id");
    s.name = optString(j, "name");
    s.version = optString(j, "version");
    s.product = optString(j, "product");
    s.url = optString(j, "url");
    return s;
}

const char* platformName() {
#if defined(__ANDROID__)
    return "android";
#elif defined(__EMSCRIPTEN__)
    return "web";
#elif defined(__APPLE__)
#if TARGET_OS_IPHONE
    return "ios";
#else
    return "macos";
#endif
#elif defined(_WIN32)
    return "windows";
#elif defined(__linux__)
    return "linux";
#else
    return "unknown";
#endif
}

bool isSupported(ServerKind kind) {
    return kind == ServerKind::Jellyfin || kind == ServerKind::Silo || kind == ServerKind::Emby ||
           kind == ServerKind::Navidrome || kind == ServerKind::Plex;
}

std::string supportNote(ServerKind kind) {
    switch (kind) {
    case ServerKind::Jellyfin:
    case ServerKind::Silo:
    case ServerKind::Emby:
    case ServerKind::Navidrome:
    case ServerKind::Plex: return "";
    case ServerKind::Audiobookshelf: return "Audiobookshelf support arrives with the Books tab in Phase 4";
    case ServerKind::Unknown: return "Firefin doesn't know this server yet";
    }
    return "";
}

} // namespace

Json toJson(const ServerInfo& s) {
    return Json{{"kind", serverKindId(s.kind)}, {"kindName", serverKindName(s.kind)}, {"id", s.id},
                {"name", s.name},  {"version", s.version}, {"product", s.product}, {"url", s.url}};
}

Json toJson(const Account& a) {
    return Json{{"id", a.id},
                {"server", toJson(a.server)},
                {"userId", a.userId},
                {"userName", a.userName},
                {"createdAt", a.createdAt}};
}

CoreConfig CoreConfig::fromJson(const Json& j) {
    CoreConfig c;
    c.dataDir = optString(j, "dataDir");
    c.platform = optString(j, "platform", platformName());
    c.deviceName = optString(j, "deviceName");
    c.deviceId = optString(j, "deviceId");
    c.clientName = optString(j, "clientName", "Firefin");
    c.clientVersion = optString(j, "clientVersion", FIREFIN_VERSION);
    c.audioOutput = optString(j, "audioOutput", "default");
    c.videoOutput = optString(j, "videoOutput", "auto");
    c.videoDir = optString(j, "videoDir", "");
    return c;
}

Core::Core(CoreConfig config) : config_(std::move(config)) {
    if (config_.dataDir.empty()) throw Error(ErrorCode::InvalidArgument, "dataDir is required");
    if (config_.platform.empty()) config_.platform = platformName();
    std::string dbPath = ":memory:";
    if (config_.dataDir != ":memory:") {
        std::error_code ec;
        std::filesystem::create_directories(config_.dataDir, ec);
        const std::filesystem::path db = std::filesystem::path(config_.dataDir) / "firefin.db";
        renameOldDatabase(config_.dataDir, db);
        dbPath = db.string();
    }
    db_ = std::make_unique<Database>(dbPath);

    if (config_.deviceId.empty()) {
        Json stored = getSetting("device.id", nullptr);
        if (stored.is_string() && !stored.get<std::string>().empty()) {
            config_.deviceId = stored.get<std::string>();
        } else {
            config_.deviceId = randomHex(16);
            setSetting("device.id", config_.deviceId);
        }
    }
    if (config_.deviceName.empty()) config_.deviceName = std::string("Firefin on ") + config_.platform;
    if (config_.clientVersion.empty()) config_.clientVersion = FIREFIN_VERSION;

    identity_.clientName = config_.clientName;
    identity_.clientVersion = config_.clientVersion;
    identity_.deviceName = config_.deviceName;
    identity_.deviceId = config_.deviceId;

    http_ = makeBuiltinTransport();
    streams_ = makeBuiltinStreamTransport();
    sockets_ = makeBuiltinSocketTransport();
    connect_ = std::make_unique<Connect>(*this);
    updates_ = std::make_unique<Updates>(*this);
    secrets_ = std::make_unique<DatabaseSecretStore>(*db_);
    musicLibrary_ = std::make_unique<MusicLibrary>(*db_);
    musicLibrary_->setRetryDelay(std::chrono::milliseconds(std::max(0, config_.retryDelayMs)));
    registerCommands();
    log::info(kTag, "Firefin core " + std::string(FIREFIN_VERSION) + " started on " + config_.platform);
}

Core::~Core() {
    updates_.reset();
    stopDj();
}

void Core::setHttp(std::unique_ptr<HttpTransport> http) {
    std::lock_guard<std::mutex> lock(setupMutex_);
    http_ = std::move(http);
}

void Core::setSecrets(std::unique_ptr<SecretStore> secrets) {
    std::lock_guard<std::mutex> lock(setupMutex_);
    secrets_ = std::move(secrets);
}

void Core::setStreams(std::unique_ptr<StreamTransport> streams) {
    std::lock_guard<std::mutex> lock(setupMutex_);
    streams_ = streams ? std::shared_ptr<StreamTransport>(std::move(streams)) : makeBuiltinStreamTransport();
}

void Core::setSockets(std::unique_ptr<SocketTransport> sockets) {
    std::lock_guard<std::mutex> lock(setupMutex_);
    sockets_ = sockets ? std::shared_ptr<SocketTransport>(std::move(sockets)) : makeBuiltinSocketTransport();
}

std::shared_ptr<SocketTransport> Core::socketTransport() {
    std::lock_guard<std::mutex> lock(setupMutex_);
    return sockets_;
}

std::shared_ptr<StreamTransport> Core::streamTransport() {
    std::lock_guard<std::mutex> lock(setupMutex_);
    return streams_;
}

std::unique_ptr<ByteStream> Core::openStream(const std::string& url, const Headers& headers) {
    std::shared_ptr<StreamTransport> t;
    {
        std::lock_guard<std::mutex> lock(setupMutex_);
        t = streams_;
    }
    return std::make_unique<ByteStream>(std::move(t), url, headers);
}

void Core::setEventSink(EventSink sink) {
    std::lock_guard<std::mutex> lock(eventMutex_);
    eventSink_ = std::move(sink);
}

void Core::emit(const std::string& type, const Json& data) {
    std::lock_guard<std::mutex> lock(eventMutex_);
    if (!eventSink_) return;
    try {
        eventSink_(type, data.dump(-1, ' ', false, Json::error_handler_t::replace));
    } catch (const std::exception& e) {
        log::warn(kTag, std::string("Event sink failed: ") + e.what());
    }
}

HttpTransport& Core::http() {
    std::lock_guard<std::mutex> lock(setupMutex_);
    if (!http_) throw Error(ErrorCode::Internal, "No HTTP client: the app must supply one (ff_core_set_http)");
    return *http_;
}

SecretStore& Core::secrets() {
    std::lock_guard<std::mutex> lock(setupMutex_);
    return *secrets_;
}

std::unique_ptr<Connector> Core::connectorFor(ServerKind kind) {
    switch (kind) {
    case ServerKind::Jellyfin:
    case ServerKind::Silo:
    case ServerKind::Emby: return makeJellyfinConnector(http(), identity_);
    case ServerKind::Navidrome: return makeSubsonicConnector(http(), identity_);
    case ServerKind::Plex: return makePlexConnector(http(), identity_);
    default: throw Error(ErrorCode::Unsupported, supportNote(kind));
    }
}

// ---------------------------------------------------------------- storage helpers

Json Core::getSetting(const std::string& key, const Json& fallback) {
    auto rows = db_->query("SELECT value FROM settings WHERE key = ?", {key});
    if (rows.empty() || !rows[0][0]) return fallback;
    try {
        return Json::parse(*rows[0][0]);
    } catch (const std::exception&) {
        return fallback;
    }
}

void Core::setSetting(const std::string& key, const Json& value) {
    if (value.is_null()) {
        db_->run("DELETE FROM settings WHERE key = ?", {key});
        return;
    }
    db_->run("INSERT INTO settings(key, value) VALUES(?, ?) ON CONFLICT(key) DO UPDATE SET value = excluded.value",
             {key, value.dump()});
}

static Account accountFromRow(const Database::Row& r) {
    Account a;
    a.id = r[0].value_or("");
    a.server.kind = serverKindFromId(r[1].value_or(""));
    a.server.id = r[2].value_or("");
    a.server.name = r[3].value_or("");
    a.server.url = r[4].value_or("");
    a.server.version = r[5].value_or("");
    a.server.product = r[6].value_or("");
    a.userId = r[7].value_or("");
    a.userName = r[8].value_or("");
    a.createdAt = std::stoll(r[9].value_or("0"));
    return a;
}

static const char* kAccountColumns =
    "id, server_kind, server_id, server_name, server_url, server_version, server_product, user_id, user_name, "
    "created_at";

std::vector<Account> Core::accounts() {
    std::vector<Account> out;
    for (const auto& r : db_->query(std::string("SELECT ") + kAccountColumns + " FROM accounts ORDER BY created_at"))
        out.push_back(accountFromRow(r));
    return out;
}

Account Core::account(const std::string& accountId) {
    auto rows = db_->query(std::string("SELECT ") + kAccountColumns + " FROM accounts WHERE id = ?", {accountId});
    if (rows.empty()) throw Error(ErrorCode::NotFound, "No account " + accountId);
    return accountFromRow(rows[0]);
}

Session Core::session(const Account& a) {
    auto token = secrets().get("token." + a.id);
    if (!token || token->empty())
        throw Error(ErrorCode::Auth, "Signed out of " + a.server.name + ". Sign in again.");
    return Session{a.server, a.userId, *token};
}

Core::Open Core::open(const std::string& accountId) {
    if (accountId.empty()) throw Error(ErrorCode::InvalidArgument, "Missing parameter \"accountId\"");
    Open o;
    o.account = account(accountId);
    o.session = session(o.account);
    o.connector = connectorFor(o.account.server.kind);
    return o;
}

std::optional<Library> Core::cachedLibrary(const std::string& accountId, const std::string& libraryId) {
    for (auto& l : cachedLibraries(accountId))
        if (l.id == libraryId) return l;
    return std::nullopt;
}

void Core::saveLibraries(const std::string& accountId, const std::vector<Library>& libraries) {
    db_->transaction([&] {
        db_->run("DELETE FROM libraries WHERE account_id = ?", {accountId});
        for (const Library& l : libraries) {
            db_->run("INSERT INTO libraries(account_id, id, name, collection_type, tab, image_tag, sort_index) "
                     "VALUES(?, ?, ?, ?, ?, ?, ?)",
                     {accountId, l.id, l.name, l.collectionType, tabId(l.tab), l.imageTag, l.sortIndex});
        }
    });
}

ServerInfo Core::serverParam(const Json& p) {
    ServerInfo server;
    if (p.is_object() && p.contains("server") && p["server"].is_object())
        server = serverFromJson(p["server"]);
    else
        server = discoverServer(http(), identity_, requireString(p, "address"));
    if (server.url.empty()) throw Error(ErrorCode::InvalidArgument, "The server has no address");
    if (!isSupported(server.kind)) throw Error(ErrorCode::Unsupported, supportNote(server.kind));
    return server;
}

Account Core::finishSignIn(Connector& connector, const SignInResult& r) {
    Account a;
    a.server = r.server;
    a.userId = r.userId;
    a.userName = r.userName;
    a.id = (a.server.id.empty() ? a.server.url : a.server.id) + "." + a.userId;
    a.createdAt = nowSeconds();

    db_->run(std::string("INSERT INTO accounts(") + kAccountColumns +
                 ") VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?) ON CONFLICT(id) DO UPDATE SET "
                 "server_name = excluded.server_name, server_url = excluded.server_url, "
                 "server_version = excluded.server_version, server_product = excluded.server_product, "
                 "user_name = excluded.user_name",
             {a.id, serverKindId(a.server.kind), a.server.id, a.server.name, a.server.url, a.server.version,
              a.server.product, a.userId, a.userName, static_cast<std::int64_t>(a.createdAt)});
    secrets().put("token." + a.id, r.token);
    log::info(kTag, "Signed in to " + a.server.name + " as " + a.userName);

    // Fetch the libraries now, so the bottom bar is right the moment sign-in finishes.
    try {
        auto libs = connector.libraries(Session{a.server, a.userId, r.token});
        for (auto& l : libs) l.accountId = a.id;
        saveLibraries(a.id, libs);
    } catch (const Error& e) {
        log::warn(kTag, std::string("Signed in, but the libraries didn't load: ") + e.what());
    }
    connect_->accountsChanged();
    return account(a.id);
}

std::vector<Library> Core::cachedLibraries(const std::string& accountId) {
    std::vector<Library> out;
    for (const auto& r : db_->query("SELECT id, name, collection_type, tab, image_tag, sort_index FROM libraries "
                                    "WHERE account_id = ? ORDER BY sort_index",
                                    {accountId})) {
        Library l;
        l.accountId = accountId;
        l.id = r[0].value_or("");
        l.name = r[1].value_or("");
        l.collectionType = r[2].value_or("");
        l.tab = tabFromId(r[3].value_or("")).value_or(Tab::MoviesTv);
        l.imageTag = r[4].value_or("");
        l.sortIndex = std::stoi(r[5].value_or("0"));
        out.push_back(std::move(l));
    }
    return out;
}

// ---------------------------------------------------------------- the command bus

Json Core::call(const std::string& method, const Json& params) {
    try {
        auto it = commands_.find(method);
        if (it == commands_.end()) throw Error(ErrorCode::NotFound, "Unknown command \"" + method + "\"");
        return Json{{"ok", true}, {"result", it->second(params)}};
    } catch (const Error& e) {
        // Every failure is in the log (the phone's logcat too), so a report from the phone says what went wrong.
        if (e.code() == ErrorCode::Internal || e.code() == ErrorCode::Database)
            log::error(kTag, method + ": " + e.what());
        else
            log::info(kTag, method + " failed: " + e.what());
        Json err{{"code", errorCodeName(e.code())}, {"message", e.what()}};
        if (e.httpStatus()) err["status"] = e.httpStatus();
        return Json{{"ok", false}, {"error", err}};
    } catch (const Json::exception& e) {
        return Json{{"ok", false}, {"error", {{"code", "invalid_argument"}, {"message", e.what()}}}};
    } catch (const std::exception& e) {
        log::error(kTag, method + " failed: " + e.what());
        return Json{{"ok", false}, {"error", {{"code", "internal"}, {"message", e.what()}}}};
    }
}

std::string Core::callText(const std::string& method, const std::string& paramsJson) {
    Json params = Json::object();
    if (!paramsJson.empty()) {
        try {
            params = Json::parse(paramsJson);
        } catch (const std::exception& e) {
            return Json{{"ok", false},
                        {"error", {{"code", "invalid_argument"}, {"message", std::string("Bad JSON: ") + e.what()}}}}
                .dump();
        }
    }
    // Invalid UTF-8 from a server must never take the app down: replace it.
    return call(method, params).dump(-1, ' ', false, Json::error_handler_t::replace);
}

void Core::registerCommands() {
    // ---- about
    commands_["core.info"] = [this](const Json&) {
        return Json{{"version", FIREFIN_VERSION},
                    {"appVersion", config_.clientVersion},
                    {"platform", config_.platform},
                    {"deviceName", identity_.deviceName},
                    {"deviceId", identity_.deviceId},
                    {"sqlite", Database::sqliteVersion()},
                    {"schema", db_->schemaVersion()},
                    {"audioEngine", std::string("Sonica ") + sonica_version()},
                    {"builtinHttp", makeBuiltinTransport() != nullptr}};
    };

    // ---- servers and accounts
    commands_["server.discover"] = [this](const Json& p) {
        ServerInfo s = discoverServer(http(), identity_, requireString(p, "address"));
        Json j = toJson(s);
        j["supported"] = isSupported(s.kind);
        j["note"] = supportNote(s.kind);
        return j;
    };

    commands_["auth.signIn"] = [this](const Json& p) {
        ServerInfo server = serverParam(p);
        auto connector = connectorFor(server.kind);
        SignInResult r = connector->signIn(server, requireString(p, "username"), optString(p, "password"));
        return toJson(finishSignIn(*connector, r));
    };

    // Quick Connect: the app shows a code, the person approves it on a device that is already signed in, and the
    // app's polling of auth.quickConnect.check then finishes the sign-in.
    commands_["auth.quickConnect.available"] = [this](const Json& p) {
        ServerInfo server = serverParam(p);
        return Json{{"available", connectorFor(server.kind)->quickConnectEnabled(server)}};
    };

    commands_["auth.quickConnect.start"] = [this](const Json& p) {
        ServerInfo server = serverParam(p);
        QuickConnectCode c = connectorFor(server.kind)->quickConnectStart(server);
        return Json{{"code", c.code}, {"secret", c.secret}, {"server", toJson(server)}};
    };

    commands_["auth.quickConnect.check"] = [this](const Json& p) {
        ServerInfo server = serverParam(p);
        const std::string secret = requireString(p, "secret");
        auto connector = connectorFor(server.kind);
        if (!connector->quickConnectCheck(server, secret)) return Json{{"approved", false}};
        SignInResult r = connector->quickConnectSignIn(server, secret);
        return Json{{"approved", true}, {"account", toJson(finishSignIn(*connector, r))}};
    };

    commands_["accounts.list"] = [this](const Json&) {
        Json list = Json::array();
        for (const Account& a : accounts()) list.push_back(toJson(a));
        return list;
    };

    commands_["accounts.remove"] = [this](const Json& p) {
        Account a = account(requireString(p, "accountId"));
        try {
            if (auto token = secrets().get("token." + a.id))
                connectorFor(a.server.kind)->signOut(Session{a.server, a.userId, *token});
        } catch (const std::exception& e) {
            log::warn(kTag, std::string("Sign-out request failed (removing anyway): ") + e.what());
        }
        secrets().remove("token." + a.id);
        db_->run("DELETE FROM accounts WHERE id = ?", {a.id});
        connect_->accountsChanged();
        return Json{{"removed", a.id}};
    };

    // ---- diagnostics
    // Reads the start of a file the way the players do (on a thread of its own, through the app's streams), so
    // the app can check a server can stream, and the JNI tests can exercise streams, events and core threads.
    commands_["diagnostics.streamCheck"] = [this](const Json& p) {
        const std::string url = requireString(p, "url");
        Headers headers;
        if (p.contains("headers") && p["headers"].is_object())
            for (const auto& [k, v] : p["headers"].items())
                if (v.is_string()) headers.emplace_back(k, v.get<std::string>());
        const long long want = std::max<long long>(1, params::optInt(p, "bytes", 1 << 20));
        const long long offset = std::max<long long>(0, params::optInt(p, "offset", 0));
        Json result;
        std::string error;
        std::thread worker([&] {
            const auto started = std::chrono::steady_clock::now();
            auto stream = openStream(url, headers);
            if (!stream->open()) {
                error = stream->error();
                return;
            }
            if (!stream->seek(offset)) {
                error = "The file is shorter than that";
                return;
            }
            std::uint32_t crc = 0xFFFFFFFFu;
            long long got = 0;
            std::vector<unsigned char> buf(64 * 1024);
            while (got < want) {
                const long long n = stream->read(buf.data(), static_cast<size_t>(std::min<long long>(
                                                                  want - got, static_cast<long long>(buf.size()))));
                if (n < 0) {
                    error = stream->error();
                    return;
                }
                if (n == 0) break;
                for (long long i = 0; i < n; ++i) {
                    crc ^= buf[static_cast<size_t>(i)];
                    for (int b = 0; b < 8; ++b) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
                }
                got += n;
            }
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now() - started)
                                .count();
            result = Json{{"size", stream->size()}, {"read", got}, {"crc32", crc ^ 0xFFFFFFFFu}, {"ms", ms}};
            emit("diagnostics.streamCheck", result);
        });
        worker.join();
        if (!error.empty()) throw Error(ErrorCode::Network, error);
        return result;
    };

    // ---- libraries and tabs
    commands_["libraries.list"] = [this](const Json& p) {
        const std::string only = optString(p, "accountId");
        const bool refresh = p.is_object() && p.value("refresh", false);
        const std::string tabFilter = optString(p, "tab");
        const int imageWidth = p.is_object() ? p.value("imageWidth", 400) : 400;

        Json libs = Json::array();
        Json errors = Json::array();
        bool stale = false;
        for (const Account& a : accounts()) {
            if (!only.empty() && a.id != only) continue;
            std::vector<Library> list = cachedLibraries(a.id);
            std::optional<Session> s;
            try {
                s = session(a);
                if (refresh || list.empty()) {
                    list = connectorFor(a.server.kind)->libraries(*s);
                    for (auto& l : list) l.accountId = a.id;
                    saveLibraries(a.id, list);
                }
            } catch (const Error& e) {
                stale = true;
                errors.push_back(Json{{"accountId", a.id}, {"code", errorCodeName(e.code())}, {"message", e.what()}});
            }
            for (const Library& l : list) {
                if (!tabFilter.empty() && tabFilter != tabId(l.tab)) continue;
                std::string image;
                if (s) {
                    try {
                        image = connectorFor(a.server.kind)->libraryImageUrl(*s, l, imageWidth);
                    } catch (const Error&) {
                    }
                }
                libs.push_back(Json{{"accountId", a.id},
                                    {"serverName", a.server.name},
                                    {"id", l.id},
                                    {"name", l.name},
                                    {"collectionType", l.collectionType},
                                    {"tab", tabId(l.tab)},
                                    {"imageUrl", image}});
            }
        }
        return Json{{"libraries", libs}, {"stale", stale}, {"errors", errors}};
    };

    commands_["tabs.available"] = [this](const Json&) {
        std::map<std::string, int> counts;
        for (const auto& r : db_->query("SELECT tab, COUNT(*) FROM libraries GROUP BY tab"))
            counts[r[0].value_or("")] = std::stoi(r[1].value_or("0"));
        Json tabs = Json::array();
        for (Tab t : allTabs()) {
            const int n = counts.count(tabId(t)) ? counts[tabId(t)] : 0;
            if (t != Tab::Profile && n == 0) continue;
            tabs.push_back(Json{{"id", tabId(t)}, {"title", tabTitle(t)}, {"libraryCount", n}});
        }
        return Json{{"tabs", tabs}};
    };

    // ---- themes
    commands_["themes.list"] = [](const Json&) {
        Json list = Json::array();
        for (const auto& t : themeSummaries())
            list.push_back(Json{{"id", t.id}, {"name", t.name}, {"tagline", t.tagline}});
        return list;
    };
    commands_["themes.get"] = [](const Json& p) { return builtinTheme(requireString(p, "id")); };
    commands_["themes.current"] = [this](const Json&) {
        const Json id = getSetting("ui.theme", "cinema");
        try {
            return builtinTheme(id.is_string() ? id.get<std::string>() : "cinema");
        } catch (const Error&) {
            return builtinTheme("cinema");
        }
    };
    commands_["themes.validate"] = [](const Json& p) {
        Json problems = Json::array();
        for (const auto& s : validateTheme(requireField(p, "theme"))) problems.push_back(s);
        return Json{{"valid", problems.empty()}, {"problems", problems}};
    };

    registerMediaCommands();
    registerMusicCommands();
    registerVideoCommands();
    registerConnectCommands();
    registerUpdateCommands();
    registerDeckCommands();

    // ---- settings
    commands_["settings.get"] = [this](const Json& p) {
        return getSetting(requireString(p, "key"), p.is_object() && p.contains("default") ? p["default"] : Json());
    };
    commands_["settings.set"] = [this](const Json& p) {
        const std::string key = requireString(p, "key");
        const Json value = p.contains("value") ? p["value"] : Json();
        if (key == "ui.theme") builtinTheme(value.is_string() ? value.get<std::string>() : "");  // throws if unknown
        setSetting(key, value);
        if (key == "updates.auto") updates_->wake();
        return Json{{"key", key}, {"value", value}};
    };
}

// In-app updates (updates.hpp): the newest release on GitHub, downloaded and checked, for the app to put in place.
void Core::registerUpdateCommands() {
    commands_["app.update.start"] = [this](const Json& p) {
        return updates_->start(params::optBool(p, "selfUpdate", false), optString(p, "why"));
    };
    commands_["app.update.check"] = [this](const Json&) { return updates_->check(); };
    commands_["app.update.download"] = [this](const Json& p) { return updates_->download(params::optBool(p, "wait", false)); };
    commands_["app.update.status"] = [this](const Json&) { return updates_->status(); };
    commands_["app.update.offered"] = [this](const Json&) { return updates_->offered(); };
    commands_["app.update.discard"] = [this](const Json& p) { return updates_->discard(optString(p, "why")); };
}

} // namespace firefin
