// Connect: the user's other devices, and this app as one they can control. See connect.hpp.
#include "connect.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <cstdlib>
#include <initializer_list>
#include <set>

#include "finstack/core.hpp"
#include "finstack/error.hpp"
#include "finstack/log.hpp"
#include "finstack/music.hpp"

namespace finstack {
namespace {

const char* kTag = "connect";
// After something last played here, the sockets stay open this long when the app isn't keeping them (a phone in a
// pocket can still be told to play again for a while).
constexpr auto kListenAfterPlaying = std::chrono::minutes(10);
// A socket that has heard nothing for this long (not even the server's answer to a keep-alive) is opened again.
constexpr auto kSilentFor = std::chrono::minutes(3);

int64_t wallMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}

// Days from 1970-01-01 to a date (Howard Hinnant's days_from_civil).
int64_t daysFromCivil(int y, int m, int d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = static_cast<unsigned>((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

// "2026-12-06T17:16:40.77868Z" as milliseconds since 1970; 0 when it isn't a time.
int64_t isoMs(const std::string& iso) {
    if (iso.size() < 19 || iso[4] != '-' || iso[7] != '-' || (iso[10] != 'T' && iso[10] != ' ')) return 0;
    const auto num = [&](size_t at, size_t n) {
        int v = 0;
        for (size_t i = at; i < at + n; i++) {
            if (i >= iso.size() || !std::isdigit(static_cast<unsigned char>(iso[i]))) return -1;
            v = v * 10 + (iso[i] - '0');
        }
        return v;
    };
    const int y = num(0, 4), mo = num(5, 2), d = num(8, 2), h = num(11, 2), mi = num(14, 2), s = num(17, 2);
    if (y < 1970 || mo < 1 || mo > 12 || d < 1 || d > 31 || h < 0 || mi < 0 || s < 0) return 0;
    size_t at = 19;
    int64_t ms = 0;
    if (at < iso.size() && iso[at] == '.') {
        int64_t scale = 100;
        for (at++; at < iso.size() && std::isdigit(static_cast<unsigned char>(iso[at])); at++) {
            ms += (iso[at] - '0') * scale;
            scale /= 10;
        }
    }
    int64_t offsetMin = 0;
    if (at + 6 <= iso.size() && (iso[at] == '+' || iso[at] == '-')) {
        const int oh = num(at + 1, 2), om = num(at + 4, 2);
        if (oh >= 0 && om >= 0) offsetMin = (oh * 60 + om) * (iso[at] == '+' ? 1 : -1);
    }
    return ((daysFromCivil(y, mo, d) * 86400 + h * 3600 + mi * 60 + s) - offsetMin * 60) * 1000 + ms;
}

// The time now as the servers write it.
std::string isoNow() {
    const int64_t ms = wallMs();
    const std::time_t t = static_cast<std::time_t>(ms / 1000);
    std::tm tm{};
#if defined(_WIN32)
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    char buf[64];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                  tm.tm_hour, tm.tm_min, tm.tm_sec, static_cast<int>(ms % 1000));
    return buf;
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool hasAny(const std::string& text, std::initializer_list<const char*> words) {
    for (const char* w : words)
        if (text.find(w) != std::string::npos) return true;
    return false;
}

// What sort of device it seems to be, for its icon: "phone", "tablet", "tv", "browser" or "computer".
std::string kindOf(const RemoteSession& s) {
    const std::string c = lower(s.client), n = " " + lower(s.deviceName) + " ";
    if (hasAny(c, {"android tv", "androidtv", "roku", "kodi", "tizen", "webos", "fire tv", "tvos", "apple tv", "xbox"}) ||
        hasAny(n, {" tv ", " tv-", "-tv ", "shield", "roku", "fire stick", "firestick", "chromecast", "bravia"}))
        return "tv";
    if (hasAny(c, {"web"}) || hasAny(n, {"chrome", "firefox", "safari", "edge", "opera", "brave", "vivaldi"}))
        return "browser";
    if (hasAny(n, {"ipad", "tablet", " tab "})) return "tablet";
    if (hasAny(c, {"android", "ios", "iphone", "finamp", "symfonium", "streamyfin", "swiftfin", "findroid"}) ||
        hasAny(n, {"iphone", "phone", "pixel", "galaxy", " sm-", "oneplus", "xiaomi", "redmi", "motorola", "moto "}))
        return "phone";
    return "computer";
}

bool isVideo(const MediaItem& m) {
    if (m.mediaType == "Video") return true;
    if (m.mediaType == "Audio") return false;
    return m.type == ItemType::Movie || m.type == ItemType::Episode || m.type == ItemType::Video ||
           m.type == ItemType::MusicVideo;
}

Json deviceJson(const std::string& accountId, const std::string& serverName, const RemoteSession& s) {
    Json j{{"id", s.id},
           {"accountId", accountId},
           {"serverName", serverName},
           {"self", false},
           {"deviceId", s.deviceId},
           {"name", s.deviceName.empty() ? s.client : s.deviceName},
           {"client", s.client},
           {"version", s.clientVersion},
           {"kind", kindOf(s)},
           {"canControl", s.canControl},
           {"canPlay", s.canControl && s.canPlayAudio},
           {"canPlayVideo", s.canControl && s.canPlayVideo},
           {"lastActive", s.lastActive},
           {"volume", s.volume},
           {"shuffle", s.shuffle},
           {"repeat", s.repeat}};
    if (s.nowPlaying) {
        MediaItem m = *s.nowPlaying;
        m.accountId = accountId;
        j["item"] = songJson(m);
        j["video"] = isVideo(m);
        j["playing"] = !s.paused;
        j["paused"] = s.paused;
        j["positionMs"] = Connect::positionNow(s);
        j["durationMs"] = m.runtimeMs;
        j["queueCount"] = static_cast<int64_t>(s.queue.size());
        j["queueIndex"] = s.queueIndex;
    } else {
        j["item"] = nullptr;
        j["video"] = false;
        j["playing"] = false;
        j["paused"] = false;
        j["positionMs"] = 0;
        j["durationMs"] = 0;
        j["queueCount"] = 0;
        j["queueIndex"] = -1;
    }
    return j;
}

std::chrono::seconds backoff(int failures) {
    int s = 2;
    for (int i = 1; i < failures && s < 60; i++) s *= 2;
    return std::chrono::seconds(std::min(s, 60));
}

bool speaksJellyfin(ServerKind k) { return k == ServerKind::Jellyfin || k == ServerKind::Emby || k == ServerKind::Silo; }

} // namespace

Connect::Connect(Core& core) : core_(core) {}

Connect::~Connect() {
    {
        std::lock_guard<std::mutex> lock(wakeMutex_);
        stopping_ = true;
    }
    wakeCv_.notify_all();
    if (thread_.joinable()) thread_.join();
}

int64_t Connect::positionNow(const RemoteSession& s) {
    int64_t pos = s.positionMs;
    if (s.nowPlaying && !s.paused) {
        const int64_t at = isoMs(s.positionAt);
        if (at > 0) pos += std::clamp<int64_t>(wallMs() - at, 0, 10 * 60 * 1000);
    }
    const int64_t length = s.nowPlaying ? s.nowPlaying->runtimeMs : 0;
    if (length > 0) pos = std::min(pos, length);
    return std::max<int64_t>(0, pos);
}

void Connect::ensureThread() {
    std::lock_guard<std::mutex> lock(wakeMutex_);
    if (stopping_ || thread_.joinable()) return;
    thread_ = std::thread([this] { run(); });
}

void Connect::wake() {
    {
        std::lock_guard<std::mutex> lock(wakeMutex_);
        woken_ = true;
    }
    wakeCv_.notify_all();
}

void Connect::accountsChanged() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (watching_) refreshAt_ = Clock::now();
    }
    wake();
}

void Connect::listen(bool on) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        listening_ = true;
        always_ = on;
    }
    ensureThread();
    wake();
}

void Connect::watch(bool on, bool fast) {
    bool start = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        start = on && !watching_;
        watching_ = on;
        fast_ = on && fast;
        // Shown again: asked for straight away rather than at the next turn.
        if (start || fast_) refreshAt_ = Clock::now();
    }
    if (on) ensureThread();
    wake();
}

Json Connect::devices(bool refresh) {
    bool stale = refresh;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto now = Clock::now();
        if (known_.empty()) stale = true;
        for (const auto& [id, k] : known_)
            if (!k.fetched || now - k.fetchedAt > std::chrono::seconds(5)) stale = true;
    }
    if (stale) fetchAll();
    Json self = core_.selfDevice();
    std::lock_guard<std::mutex> lock(mutex_);
    Json out = devicesLocked();
    out["devices"].insert(out["devices"].begin(), self);
    return out;
}

Json Connect::devicesLocked() {
    std::vector<Json> others;
    Json errors = Json::array();
    for (const auto& [id, k] : known_) {
        for (const auto& s : k.sessions) others.push_back(deviceJson(id, k.serverName, s));
        if (!k.error.empty()) errors.push_back(Json{{"accountId", id}, {"serverName", k.serverName}, {"message", k.error}});
    }
    // Playing first, then paused, then the ones doing nothing; by name within each.
    const auto rank = [](const Json& d) { return d.value("playing", false) ? 0 : d.value("item", Json()).is_object() ? 1 : 2; };
    std::stable_sort(others.begin(), others.end(), [&](const Json& a, const Json& b) {
        if (rank(a) != rank(b)) return rank(a) < rank(b);
        return lower(a.value("name", std::string())) < lower(b.value("name", std::string()));
    });
    Json list = Json::array();
    for (auto& d : others) list.push_back(std::move(d));
    return Json{{"devices", list}, {"errors", errors}};
}

std::optional<RemoteSession> Connect::session(const std::string& accountId, const std::string& sessionId) {
    fetch(accountId);
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = known_.find(accountId);
    if (it == known_.end()) return std::nullopt;
    for (const auto& s : it->second.sessions)
        if (s.id == sessionId) return s;
    return std::nullopt;
}

void Connect::commanded(const std::string& accountId, const std::string& sessionId, const std::string& command,
                        int64_t positionMs) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = known_.find(accountId);
        if (it != known_.end()) {
            for (auto& s : it->second.sessions) {
                if (s.id != sessionId) continue;
                const int64_t at = positionNow(s);
                if (command == "pause" || (command == "toggle" && !s.paused)) {
                    s.paused = true;
                    s.positionMs = at;
                } else if (command == "resume" || command == "toggle") {
                    s.paused = false;
                    s.positionMs = at;
                } else if (command == "seek") {
                    s.positionMs = positionMs;
                } else if (command == "stop") {
                    s.nowPlaying.reset();
                    s.queue.clear();
                    s.queueIndex = -1;
                }
                s.positionAt = isoNow();
            }
        }
        // What the device did is heard again shortly (it tells the server, then the server tells us).
        refreshAt_ = Clock::now() + std::chrono::milliseconds(1500);
    }
    changed();
    ensureThread();
    wake();
}

void Connect::fetch(const std::string& accountId) {
    std::string serverName;
    try {
        Core::Open o = core_.open(accountId);
        serverName = o.account.server.name;
        store(accountId, serverName, o.connector->sessions(o.session));
    } catch (const Error& e) {
        std::lock_guard<std::mutex> lock(mutex_);
        Known& k = known_[accountId];
        if (!serverName.empty()) k.serverName = serverName;
        k.fetched = true;
        k.fetchedAt = Clock::now();
        // A server type without other devices (Plex, Navidrome for now) is simply left out.
        k.error = e.code() == ErrorCode::Unsupported ? std::string() : std::string(e.what());
        if (e.code() != ErrorCode::Unsupported) k.sessions.clear();
    }
}

void Connect::fetchAll() {
    std::set<std::string> ids;
    for (const Account& a : core_.accounts()) {
        ids.insert(a.id);
        fetch(a.id);
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto it = known_.begin(); it != known_.end();) it = ids.count(it->first) ? std::next(it) : known_.erase(it);
    }
    changed();
}

void Connect::store(const std::string& accountId, const std::string& serverName, std::vector<RemoteSession> sessions) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        Known& k = known_[accountId];
        k.serverName = serverName;
        k.sessions = std::move(sessions);
        k.fetched = true;
        k.fetchedAt = Clock::now();
        k.error.clear();
    }
    changed();
}

// Tells the app when the other devices changed (what plays, where it is, what they can do).
void Connect::changed() {
    Json list;
    std::string sig;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& [id, k] : known_)
            for (const auto& s : k.sessions)
                sig += s.id + "|" + (s.nowPlaying ? s.nowPlaying->id : "") + "|" + (s.paused ? "p" : "") + "|" + s.positionAt +
                       "|" + std::to_string(s.positionMs) + "|" + (s.canControl ? "c" : "") + "|" + s.deviceName + "|" +
                       std::to_string(s.volume) + s.repeat + (s.shuffle ? "s" : "") + std::to_string(s.queueIndex) + "\n";
        if (sig == lastEmitted) return;
        lastEmitted = sig;
        list = devicesLocked();
    }
    list["devices"].insert(list["devices"].begin(), core_.selfDevice());
    core_.emit("connect.devices", list);
}

Json Connect::status() {
    std::lock_guard<std::mutex> lock(mutex_);
    Json s = status_;
    s["listening"] = listening_;
    s["always"] = always_;
    s["watching"] = watching_;
    return s;
}

// ---------------------------------------------------------------- the thread

bool Connect::wantLines(Clock::time_point now) {
    const bool playing = core_.playingHere();
    std::lock_guard<std::mutex> lock(mutex_);
    if (playing) playedAt_ = now;
    return listening_ && (always_ || playing || now - playedAt_ < kListenAfterPlaying);
}

void Connect::run() {
    std::map<std::string, Line> lines;
    Clock::time_point nextPoll{};
    Clock::time_point deadline = Clock::now();
    while (true) {
        std::deque<Message> got;
        {
            std::unique_lock<std::mutex> lock(wakeMutex_);
            wakeCv_.wait_until(lock, deadline, [&] { return stopping_ || woken_ || !inbox_.empty(); });
            if (stopping_) break;
            got.swap(inbox_);
            woken_ = false;
        }
        auto now = Clock::now();
        for (const Message& m : got) handle(lines, m, now);

        try {
            keepLines(lines, wantLines(now), now);
        } catch (const std::exception& e) {
            log::warn(kTag, std::string("Couldn't keep the remote control going: ") + e.what());
        }

        // The other devices: the server's live list while a screen shows them, else asked for now and then.
        bool watching, fast;
        std::optional<Clock::time_point> refreshAt;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            watching = watching_;
            fast = fast_;
            refreshAt = refreshAt_;
        }
        bool fed = false;
        for (auto& [id, line] : lines) {
            setSessionsFeed(line, watching);
            if (line.open && line.sessionsOn && now - line.sessionsHeardAt < std::chrono::seconds(45)) fed = true;
        }
        const auto every = fed ? std::chrono::seconds(45) : fast ? std::chrono::seconds(4) : std::chrono::seconds(12);
        if ((refreshAt && now >= *refreshAt) || (watching && now >= nextPoll)) {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (refreshAt_ && *refreshAt_ <= now) refreshAt_.reset();
            }
            fetchAll();
            now = Clock::now();
            nextPoll = now + every;
        } else if (watching && nextPoll > now + every) {
            nextPoll = now + every;  // just made faster
        }

        // When to look again: the next keep-alive, retry or poll, and at least every half minute.
        deadline = now + std::chrono::seconds(30);
        for (auto& [id, line] : lines) {
            if (line.open) deadline = std::min(deadline, line.sentAt + std::chrono::seconds(line.keepAliveSec));
            else if (!line.socket && !line.unsupported) deadline = std::min(deadline, line.retryAt);
        }
        if (watching) deadline = std::min(deadline, nextPoll);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (refreshAt_) deadline = std::min(deadline, *refreshAt_);
            Json sockets = Json::array();
            for (const auto& [id, line] : lines)
                sockets.push_back(Json{{"accountId", id}, {"open", line.open}, {"connecting", line.socket && !line.open},
                                       {"unsupported", line.unsupported}, {"failures", line.failures}, {"why", line.why},
                                       {"sessionsFeed", line.sessionsOn}});
            status_["sockets"] = sockets;
        }
        deadline = std::max(deadline, now + std::chrono::milliseconds(50));
    }
    // Closed without any lock held: a socket's own thread may be on its way to the inbox.
    for (auto& [id, line] : lines) line.socket.reset();
}

void Connect::keepLines(std::map<std::string, Line>& lines, bool want, Clock::time_point now) {
    std::set<std::string> ids;
    if (want)
        for (const Account& a : core_.accounts())
            if (speaksJellyfin(a.server.kind)) ids.insert(a.id);
    for (auto it = lines.begin(); it != lines.end();) {
        if (ids.count(it->first)) {
            ++it;
            continue;
        }
        if (it->second.open) log::info(kTag, "Not taking remote commands for now");
        it->second.socket.reset();
        it = lines.erase(it);
    }
    for (const std::string& id : ids) {
        Line& line = lines[id];
        if (line.unsupported) continue;
        if (!line.socket && now >= line.retryAt) openLine(id, line, now);
        if (!line.open || !line.socket) continue;
        if (now - line.sentAt >= std::chrono::seconds(line.keepAliveSec)) {
            line.socket->send(R"({"MessageType":"KeepAlive"})");
            line.sentAt = now;
        }
        if (now - line.heardAt > kSilentFor) {
            log::info(kTag, "The server's socket went quiet; opening it again");
            line.socket.reset();
            line.open = false;
            line.failures++;
            line.retryAt = now + backoff(line.failures);
            line.why = "quiet";
        }
    }
}

void Connect::openLine(const std::string& accountId, Line& line, Clock::time_point now) {
    try {
        Core::Open o = core_.open(accountId);
        const std::string url = o.connector->socketUrl(o.session);
        std::shared_ptr<SocketTransport> transport = core_.socketTransport();
        if (url.empty() || !transport) {
            line.unsupported = true;
            line.why = url.empty() ? "the server has no socket" : "this app has no sockets";
            return;
        }
        // Said again on every connection: a server that restarted has forgotten.
        try {
            o.connector->reportCapabilities(o.session);
        } catch (const Error& e) {
            log::info(kTag, std::string("Couldn't tell the server what this app can do: ") + e.what());
        }
        const int generation = ++line.generation;
        line.socket = transport->open(url, o.connector->socketHeaders(o.session),
                                      [this, accountId, generation](SocketEvent event, const std::string& text) {
                                          {
                                              std::lock_guard<std::mutex> lock(wakeMutex_);
                                              inbox_.push_back(Message{accountId, generation, event, text});
                                          }
                                          wakeCv_.notify_all();
                                      });
        line.open = false;
        line.sessionsOn = false;
        if (!line.socket) {
            line.failures++;
            line.retryAt = now + backoff(line.failures);
            line.why = "couldn't start";
        }
    } catch (const Error& e) {
        line.failures++;
        // Signed out: no point asking often.
        line.retryAt = now + (e.code() == ErrorCode::Auth ? std::chrono::seconds(300) : backoff(line.failures));
        line.why = e.what();
    }
}

void Connect::handle(std::map<std::string, Line>& lines, const Message& m, Clock::time_point now) {
    const auto it = lines.find(m.accountId);
    if (it == lines.end() || it->second.generation != m.generation || !it->second.socket) return;
    Line& line = it->second;
    switch (m.event) {
    case SocketEvent::Open:
        line.open = true;
        line.openedAt = line.heardAt = line.sentAt = now;
        line.sessionsOn = false;
        line.why.clear();
        log::info(kTag, "Taking remote commands from other devices");
        break;
    case SocketEvent::Text:
        line.heardAt = now;
        heard(m.accountId, line, m.text, now);
        break;
    case SocketEvent::Closed:
        // A connection that lasted starts the pauses between tries over.
        if (line.open && now - line.openedAt > std::chrono::seconds(60)) line.failures = 0;
        // Dropped just after asking for the live list (a server that keeps it for administrators): not asked again.
        if (line.sessionsOn && now - line.sessionsAskedAt < std::chrono::seconds(10)) {
            line.sessionsRefused = true;
            log::info(kTag, "The server won't send its list of devices over the socket; asking for it now and then instead");
        }
        line.socket.reset();
        line.open = false;
        line.sessionsOn = false;
        line.failures++;
        line.retryAt = now + backoff(line.failures);
        line.why = m.text;
        log::info(kTag, "The server's socket closed (" + m.text + "); trying again in " +
                            std::to_string(backoff(line.failures).count()) + " s");
        break;
    }
}

void Connect::heard(const std::string& accountId, Line& line, const std::string& text, Clock::time_point now) {
    Json j;
    try {
        j = Json::parse(text);
    } catch (const std::exception&) {
        return;
    }
    if (!j.is_object()) return;
    const std::string type = j.value("MessageType", std::string());
    const Json data = j.contains("Data") ? j["Data"] : Json();
    if (type == "ForceKeepAlive") {
        // How long the server waits for a keep-alive: they go at half that.
        long long timeout = 60;
        if (data.is_number()) timeout = data.get<long long>();
        else if (data.is_string()) timeout = std::atoll(data.get<std::string>().c_str());
        line.keepAliveSec = static_cast<int>(std::clamp<long long>(timeout / 2, 10, 60));
        line.socket->send(R"({"MessageType":"KeepAlive"})");
        line.sentAt = now;
    } else if (type == "Sessions") {
        try {
            Core::Open o = core_.open(accountId);
            store(accountId, o.account.server.name, o.connector->parseSessions(o.session, data));
            line.sessionsHeardAt = now;
        } catch (const std::exception& e) {
            log::info(kTag, std::string("Couldn't read the server's list of devices: ") + e.what());
        }
    } else if (type == "Playstate" || type == "Play" || type == "GeneralCommand") {
        try {
            core_.applyRemote(accountId, type, data);
        } catch (const std::exception& e) {
            log::warn(kTag, "Couldn't do what another device asked (" + type + "): " + e.what());
        }
    }
}

void Connect::setSessionsFeed(Line& line, bool on) {
    if (!line.open || !line.socket || line.sessionsOn == on || (on && line.sessionsRefused)) return;
    const Json msg = on ? Json{{"MessageType", "SessionsStart"}, {"Data", "0,1500"}}
                        : Json{{"MessageType", "SessionsStop"}, {"Data", ""}};
    if (!line.socket->send(msg.dump())) return;
    line.sessionsOn = on;
    if (on) line.sessionsAskedAt = std::chrono::steady_clock::now();
}

} // namespace finstack
