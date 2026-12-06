// In-app updates: asking GitHub for the newest release, downloading and checking this platform's file. See updates.hpp.
#include "updates.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <system_error>

#include "firefin/core.hpp"
#include "firefin/error.hpp"
#include "firefin/log.hpp"
#include "firefin/url.hpp"
#include "params.hpp"
#include "sha256.hpp"

namespace firefin {
namespace {

const char* kTag = "updates";
// Asked without a sign-in, which GitHub allows 60 times an hour for a whole household: a few times a day here.
const char* kLatest = "https://api.github.com/repos/dxtchman/Firefin/releases/latest";
const char* kReleasesPage = "https://github.com/dxtchman/Firefin/releases/latest";
constexpr long long kRetrySec = 30 * 60;     // after an automatic check or download failed
constexpr long long kSameAnswerSec = 60;     // "Check for updates" tapped again within this: the last answer
constexpr size_t kMaxNotes = 6000;
constexpr int kOpenTimeoutMs = 20000;
constexpr int kDrops = 4;                    // dropped connections a download carries on from before giving up

long long nowSeconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::string joinVersion(const std::vector<int>& v) {
    std::string out;
    for (size_t i = 0; i < v.size(); ++i) out += (i ? "." : "") + std::to_string(v[i]);
    return out;
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

long long fileSize(const std::filesystem::path& p) {
    std::error_code ec;
    const auto n = std::filesystem::file_size(p, ec);
    return ec ? -1 : static_cast<long long>(n);
}

// A file's SHA-256; "" when it can't be read.
std::string sha256File(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return {};
    Sha256 hash;
    std::vector<char> buf(256 * 1024);
    while (in) {
        in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        const std::streamsize got = in.gcount();
        if (got > 0) hash.update(buf.data(), static_cast<size_t>(got));
    }
    return in.eof() ? hash.hex() : std::string();
}

} // namespace

namespace updates {

std::vector<int> parseVersion(const std::string& text) {
    std::string s = trim(text);
    if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) s.erase(0, 1);
    std::vector<int> out;
    size_t at = 0;
    while (true) {
        size_t dot = s.find('.', at);
        if (dot == std::string::npos) dot = s.size();
        if (dot == at || dot - at > 9) return {};
        int n = 0;
        for (size_t i = at; i < dot; ++i) {
            if (s[i] < '0' || s[i] > '9') return {};
            n = n * 10 + (s[i] - '0');
        }
        out.push_back(n);
        if (dot == s.size()) break;
        at = dot + 1;
    }
    return out.size() > 6 ? std::vector<int>{} : out;
}

int compareVersions(const std::vector<int>& a, const std::vector<int>& b) {
    for (size_t i = 0; i < std::max(a.size(), b.size()); ++i) {
        const int x = i < a.size() ? a[i] : 0, y = i < b.size() ? b[i] : 0;
        if (x != y) return x < y ? -1 : 1;
    }
    return 0;
}

bool isDevelopmentVersion(const std::string& version) {
    const std::vector<int> v = parseVersion(version);
    return v.empty() || v.back() == 0;
}

std::string assetName(const std::string& platform, const std::string& version) {
    if (platform == "android") return "Firefin-" + version + ".apk";
    if (platform == "linux") return "Firefin-x86_64.AppImage";
    if (platform == "macos") return "Firefin-mac.zip";
    return {};
}

std::string checksumFor(const std::string& checksums, const std::string& fileName) {
    size_t at = 0;
    while (at < checksums.size()) {
        size_t end = checksums.find('\n', at);
        if (end == std::string::npos) end = checksums.size();
        const std::string line = trim(checksums.substr(at, end - at));
        at = end + 1;
        // "<hash>  <name>", or "<hash> *<name>" as sha256sum writes for binary files.
        const size_t space = line.find_first_of(" \t");
        if (space != 64) continue;
        std::string name = trim(line.substr(space));
        if (!name.empty() && name[0] == '*') name.erase(0, 1);
        if (name != fileName) continue;
        const std::string hash = lower(line.substr(0, 64));
        if (hash.find_first_not_of("0123456789abcdef") == std::string::npos) return hash;
    }
    return {};
}

bool isReleaseUrl(const std::string& url) {
    if (url.rfind("https://", 0) != 0) return false;
    const auto u = Url::parse(url);
    if (!u || u->scheme != "https" || u->effectivePort() != 443) return false;
    const std::string host = lower(u->host);
    static const std::string files = ".githubusercontent.com";
    return host == "github.com" ||
           (host.size() > files.size() && host.compare(host.size() - files.size(), files.size(), files) == 0);
}

} // namespace updates

using updates::compareVersions;
using updates::parseVersion;

Updates::Updates(Core& core)
    : core_(core),
      current_(core.config_.clientVersion),
      development_(updates::isDevelopmentVersion(core.config_.clientVersion)),
      everySec_(std::max(1, core.config_.updateCheckSec)) {}

Updates::~Updates() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
        if (reading_) reading_->cancel();
    }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
}

Json Updates::toJson(const Release& r) {
    return Json{{"version", r.version}, {"notes", r.notes}, {"page", r.page},   {"asset", r.asset},
                {"url", r.url},         {"size", r.size},   {"checksumsUrl", r.checksumsUrl}};
}

Updates::Release Updates::releaseFromJson(const Json& j, const std::string& platform) {
    Release r;
    r.version = params::optString(j, "version");
    r.notes = params::optString(j, "notes");
    r.page = params::optString(j, "page");
    r.asset = params::optString(j, "asset");
    r.url = params::optString(j, "url");
    r.checksumsUrl = params::optString(j, "checksumsUrl");
    r.size = params::optInt(j, "size", 0);
    // What was saved is checked again: nothing but GitHub's release files is ever fetched, under their own names.
    const std::vector<int> v = parseVersion(r.version);
    if (v.empty()) return Release{};
    r.version = joinVersion(v);
    if (!updates::isReleaseUrl(r.url) || !updates::isReleaseUrl(r.checksumsUrl) ||
        r.asset != updates::assetName(platform, r.version))
        r.asset.clear();
    if (!r.page.empty() && !updates::isReleaseUrl(r.page)) r.page.clear();
    return r;
}

bool Updates::newer(const std::string& version) const {
    const std::vector<int> v = parseVersion(version);
    return !development_ && !v.empty() && compareVersions(v, parseVersion(current_)) > 0;
}

std::filesystem::path Updates::folder() const {
    if (core_.config_.dataDir.empty() || core_.config_.dataDir == ":memory:") return {};
    return std::filesystem::path(core_.config_.dataDir) / "updates";
}

bool Updates::autoOn() {
    const Json v = core_.getSetting("updates.auto", true);
    return !v.is_boolean() || v.get<bool>();
}

// Removes every download but one version's: old ones, and a finished one once the app runs that version.
void Updates::dropDownloads(const std::string& keepVersion) {
    const std::filesystem::path dir = folder();
    if (dir.empty()) return;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        if (!keepVersion.empty() && it->path().filename() == keepVersion) continue;
        std::error_code gone;
        std::filesystem::remove_all(it->path(), gone);
        if (!gone) log::info(kTag, "Removed the old download " + it->path().filename().string());
    }
}

// What the last run left: the release it found, a finished download, and which version it was.
void Updates::loadSaved() {
    const Release release = releaseFromJson(core_.getSetting("updates.release", Json::object()), core_.config_.platform);
    const Json at = core_.getSetting("updates.checkedAt", 0);
    const Json ready = core_.getSetting("updates.ready", Json::object());
    const Json ran = core_.getSetting("updates.ranVersion", "");
    const Json offered = core_.getSetting("updates.offered", "");
    const Json skipped = core_.getSetting("updates.skipped", "");
    const std::string readyVersion = params::optString(ready, "version");
    const std::string readyFile = params::optString(ready, "file");
    const bool keep = newer(readyVersion) && fileSize(readyFile) > 0 && readyVersion == release.version;
    // What's left of older versions goes (the one this app now is, too); a part of the newest stays to be carried on.
    dropDownloads(newer(release.version) ? release.version : std::string());
    if (!keep && !readyVersion.empty()) core_.setSetting("updates.ready", nullptr);
    std::string updated;
    if (ran.is_string() && !parseVersion(ran.get<std::string>()).empty() && !parseVersion(current_).empty() &&
        compareVersions(parseVersion(current_), parseVersion(ran.get<std::string>())) > 0)
        updated = current_;
    if (!ran.is_string() || ran.get<std::string>() != current_) core_.setSetting("updates.ranVersion", current_);

    std::lock_guard<std::mutex> lock(mutex_);
    release_ = release;
    checkedAt_ = at.is_number() ? at.get<long long>() : 0;
    if (keep) {
        restoreVersion_ = readyVersion;
        readyFile_ = readyFile;
        readySha_ = params::optString(ready, "sha256");
    }
    offered_ = offered.is_string() ? offered.get<std::string>() : "";
    skipped_ = skipped.is_string() ? skipped.get<std::string>() : "";
    updatedTo_ = updated;
}

void Updates::ensureLoaded() {
    std::call_once(loadOnce_, [this] { loadSaved(); });
}

void Updates::ensureThread() {
    if (stopping_ || thread_.joinable()) return;
    thread_ = std::thread([this] { run(); });
}

Json Updates::statusLocked() const {
    const char* state = "idle";
    switch (state_) {
    case State::Idle: break;
    case State::Checking: state = "checking"; break;
    case State::Downloading: state = "downloading"; break;
    case State::Ready: state = "ready"; break;
    case State::Failed: state = "failed"; break;
    }
    const bool available = newer(release_.version);
    Json j{{"state", state},
           {"current", current_},
           {"latest", release_.version},
           {"available", available},
           {"notes", available ? release_.notes : std::string()},
           {"size", available ? release_.size : 0},
           {"asset", available ? release_.asset : std::string()},
           {"page", release_.page.empty() ? std::string(kReleasesPage) : release_.page},
           {"development", development_},
           {"selfUpdate", selfUpdate_},
           {"why", why_},
           {"checkedAt", checkedAt_}};
    if (state_ == State::Downloading) {
        j["received"] = received_;
        j["percent"] = percent_;
    }
    if (state_ == State::Ready) j["file"] = readyFile_;
    if (state_ == State::Failed) j["error"] = error_;
    // Offered once a version: when it's ready to install, or (where the app can't install it) when it's out.
    j["offer"] = available && offered_ != release_.version && (state_ == State::Ready || (started_ && !selfUpdate_));
    return j;
}

Json Updates::status() {
    ensureLoaded();
    Json j;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        j = statusLocked();
    }
    j["auto"] = autoOn();
    return j;
}

void Updates::changed() { core_.emit("app.update", status()); }

Json Updates::start(bool selfUpdate, const std::string& why) {
    ensureLoaded();
    std::string updated;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        selfUpdate_ = selfUpdate;
        why_ = selfUpdate ? std::string() : why;
        started_ = true;
        woken_ = true;
        updated.swap(updatedTo_);
        ensureThread();
    }
    // Said in the log, so a copy that never looks can be told from one that looks and finds nothing.
    log::info(kTag, development_ ? "This is a development build (" + current_ + "), which doesn't look for updates"
                                 : "Looking for updates from now on (this is " + current_ + (selfUpdate ? ", it can update itself)" : ")"));
    cv_.notify_all();
    Json j = status();
    if (!updated.empty()) j["updatedTo"] = updated;
    return j;
}

void Updates::wake() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!started_) return;
        woken_ = true;
    }
    cv_.notify_all();
}

Json Updates::offered() {
    ensureLoaded();
    std::string version;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        version = release_.version;
        offered_ = version;
    }
    core_.setSetting("updates.offered", version);
    return status();
}

Json Updates::discard(const std::string& why) {
    ensureLoaded();
    std::string version;
    Json after;
    {
        std::unique_lock<std::mutex> lock(mutex_);
        cv_.wait(lock, [&] { return stopping_ || !working_; });
        version = readyVersion_.empty() ? restoreVersion_ : readyVersion_;
        readyVersion_.clear();
        readyFile_.clear();
        readySha_.clear();
        restoreVersion_.clear();
        skipped_ = version;
        state_ = State::Failed;
        error_ = why.empty() ? "The update couldn't be used" : why;
        failCode_ = ErrorCode::Unsupported;
        after = statusLocked();
    }
    dropDownloads("");
    core_.setSetting("updates.ready", nullptr);
    // Not downloaded again by itself: the next release is.
    core_.setSetting("updates.skipped", version);
    log::warn(kTag, "The download of " + version + " was thrown away: " + why);
    core_.emit("app.update", after);
    after["auto"] = autoOn();
    return after;
}

Json Updates::check() {
    ensureLoaded();
    {
        std::unique_lock<std::mutex> lock(mutex_);
        while (working_) {
            // A download carries on; anything else is waited for (a check that just ran answers for this one too).
            if (state_ != State::Downloading) cv_.wait(lock, [&] { return stopping_ || !working_; });
            if (working_ || stopping_) {
                lock.unlock();
                return status();
            }
        }
        if (checkedAt_ > 0 && nowSeconds() - checkedAt_ < kSameAnswerSec && state_ != State::Failed) {
            lock.unlock();
            return status();
        }
        working_ = true;
    }
    try {
        doCheck();
    } catch (...) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            working_ = false;
        }
        cv_.notify_all();
        throw;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        working_ = false;
        woken_ = true;  // the thread downloads what was found, when it may
    }
    cv_.notify_all();
    return status();
}

Json Updates::download(bool wait) {
    ensureLoaded();
    {
        std::unique_lock<std::mutex> lock(mutex_);
        if (!(state_ == State::Ready && readyVersion_ == release_.version)) {
            downloadAsked_ = true;
            if (state_ == State::Idle || state_ == State::Failed) {
                state_ = State::Downloading;
                received_ = 0;
                percent_ = 0;
                error_.clear();
            }
            ensureThread();
            cv_.notify_all();
            if (wait) {
                cv_.wait(lock, [&] { return stopping_ || (!downloadAsked_ && !working_); });
                if (state_ == State::Failed) throw Error(failCode_, error_);
            }
        }
    }
    return status();
}

// ---------------------------------------------------------------- the thread

void Updates::run() {
    std::unique_lock<std::mutex> lock(mutex_);
    while (!stopping_) {
        if (working_) {
            cv_.wait(lock, [&] { return stopping_ || !working_; });
            continue;
        }
        const long long now = nowSeconds();
        const bool restore = !restoreVersion_.empty();
        const bool asked = downloadAsked_;
        // Looking by itself: only once the app is up, and never in a build made by hand.
        const bool mayLook = started_ && !development_;
        if (!mayLook) woken_ = false;
        const bool turn = mayLook && (woken_ || now >= dueAt_);
        if (restore || asked || turn) {
            working_ = true;
            if (!restore && !asked) woken_ = false;
            lock.unlock();
            try {
                if (restore) restoreReady();
                else if (asked) doDownload(true);
                else autoTurn();
            } catch (const std::exception& e) {
                log::warn(kTag, std::string("Updates: ") + e.what());
            }
            lock.lock();
            if (asked && !restore) downloadAsked_ = false;
            working_ = false;
            cv_.notify_all();
            continue;
        }
        const long long sleepSec = mayLook ? std::clamp<long long>(dueAt_ - now, 1, 3600) : 3600;
        cv_.wait_for(lock, std::chrono::seconds(sleepSec),
                     [&] { return stopping_ || woken_ || downloadAsked_ || working_ || !restoreVersion_.empty(); });
    }
}

// A download the last run finished: checked against its hash again before it's offered.
void Updates::restoreReady() {
    std::string version, file, sha;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        version = restoreVersion_;
        file = readyFile_;
        sha = readySha_;
    }
    const bool good = !sha.empty() && sha256File(file) == sha;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        restoreVersion_.clear();
        if (good) {
            readyVersion_ = version;
            if (state_ == State::Idle || state_ == State::Failed) state_ = State::Ready;
        } else {
            readyFile_.clear();
            readySha_.clear();
        }
    }
    if (!good) {
        log::warn(kTag, "The saved download of " + version + " is no longer whole; it will be downloaded again");
        dropDownloads("");
        core_.setSetting("updates.ready", nullptr);
    }
    changed();
}

// One look by itself: a check when the last one is old enough, then the download when there's something newer.
void Updates::autoTurn() {
    const long long now = nowSeconds();
    if (!autoOn()) {
        std::lock_guard<std::mutex> lock(mutex_);
        dueAt_ = now + 24 * 3600;  // turning it on wakes the thread
        return;
    }
    bool checkDue, mayTry;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        checkDue = checkedAt_ <= 0 || now - checkedAt_ >= everySec_ || checkedAt_ > now;
        mayTry = now >= retryAt_;
    }
    bool failed = false;
    if (checkDue && mayTry) {
        try {
            doCheck();
        } catch (const std::exception& e) {
            log::warn(kTag, std::string("Couldn't check for an update: ") + e.what());
            failed = true;
        }
    }
    bool want;
    std::string version;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        version = release_.version;
        const bool mobileData = core_.config_.platform == "android" && core_.metered_.load();
        want = !failed && mayTry && selfUpdate_ && newer(version) && !release_.asset.empty() &&
               readyVersion_ != version && skipped_ != version && !mobileData;
    }
    if (want) {
        doDownload(false);
        std::lock_guard<std::mutex> lock(mutex_);
        failed = readyVersion_ != version && !paused_;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (failed) retryAt_ = now + std::min(kRetrySec, everySec_);
    // Next: when the last check is old enough, or sooner to try again what failed.
    long long next = checkedAt_ > 0 ? checkedAt_ + everySec_ : now;
    if (retryAt_ > now) next = next <= now ? retryAt_ : std::min(next, retryAt_);
    dueAt_ = std::max(next, now + 1);
}

// ---------------------------------------------------------------- asking GitHub

void Updates::doCheck() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        state_ = State::Checking;
        error_.clear();
    }
    changed();

    Release found;
    try {
        HttpRequest req;
        req.url = kLatest;
        req.headers = {{"Accept", "application/vnd.github+json"},
                       {"X-GitHub-Api-Version", "2022-11-28"},
                       {"User-Agent", "Firefin/" + current_}};
        const HttpResponse res = core_.http().send(req);
        if (!res.answered())
            throw Error(ErrorCode::Network, "Couldn't reach GitHub to check" + (res.error.empty() ? "" : ": " + res.error));
        if (res.status == 403 || res.status == 429)
            throw Error(ErrorCode::Http, "GitHub is asking for a pause between checks. Try again in a while.", res.status);
        // 404: there's no release yet, which is "up to date".
        if (res.status != 404) {
            if (!res.ok())
                throw Error(ErrorCode::Http, "GitHub answered " + std::to_string(res.status) + " to the check", res.status);
            Json j;
            try {
                j = Json::parse(res.body);
            } catch (const std::exception&) {
                throw Error(ErrorCode::Parse, "GitHub's answer to the check couldn't be read");
            }
            if (!j.is_object()) throw Error(ErrorCode::Parse, "GitHub's answer to the check couldn't be read");
            const std::vector<int> v = parseVersion(params::optString(j, "tag_name"));
            // Never a draft, a pre-release, or a tag that isn't a plain version.
            if (!v.empty() && !params::optBool(j, "draft", false) && !params::optBool(j, "prerelease", false)) {
                found.version = joinVersion(v);
                found.notes = trim(params::optString(j, "body"));
                if (found.notes.size() > kMaxNotes) found.notes = found.notes.substr(0, kMaxNotes) + "…";
                found.page = params::optString(j, "html_url");
                if (!updates::isReleaseUrl(found.page)) found.page.clear();
                const std::string wanted = updates::assetName(core_.config_.platform, found.version);
                if (j.contains("assets") && j["assets"].is_array()) {
                    for (const Json& a : j["assets"]) {
                        const std::string name = params::optString(a, "name");
                        const std::string url = params::optString(a, "browser_download_url");
                        if (!updates::isReleaseUrl(url)) continue;
                        if (name == "checksums.txt") found.checksumsUrl = url;
                        if (!wanted.empty() && name == wanted) {
                            found.asset = name;
                            found.url = url;
                            found.size = std::max<long long>(0, params::optInt(a, "size", 0));
                        }
                    }
                }
            }
        }
    } catch (const Error& e) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            // A download that's ready stays ready; a check that failed, asked for or not, is shown with why.
            state_ = !readyVersion_.empty() ? State::Ready : State::Failed;
            if (state_ == State::Failed) {
                error_ = e.what();
                failCode_ = e.code();
            }
        }
        changed();
        throw;
    }

    const long long now = nowSeconds();
    core_.setSetting("updates.release", toJson(found));
    core_.setSetting("updates.checkedAt", now);
    bool drop = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        release_ = found;
        checkedAt_ = now;
        // A download of anything but the newest release is no use any more.
        if (!readyVersion_.empty() && readyVersion_ != found.version) {
            readyVersion_.clear();
            readyFile_.clear();
            readySha_.clear();
            drop = true;
        }
        state_ = readyVersion_.empty() ? State::Idle : State::Ready;
    }
    if (drop) {
        dropDownloads("");
        core_.setSetting("updates.ready", nullptr);
    }
    log::info(kTag, found.version.empty() ? "No release on GitHub yet"
                                          : "The newest release is " + found.version + " (this is " + current_ + ")");
    changed();
}

// ---------------------------------------------------------------- downloading

void Updates::doDownload(bool manual) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        paused_ = false;
    }
    // Why it can't be done, when it can't: for the app to show, and the command's error.
    std::string error;
    ErrorCode code = ErrorCode::Unsupported;
    const auto fail = [&](ErrorCode c, const std::string& text) {
        code = c;
        error = text;
    };
    bool known;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        known = checkedAt_ > 0 && !release_.version.empty();
    }
    if (!known && manual) {
        try {
            doCheck();
        } catch (const Error& e) {
            fail(e.code(), e.what());
        }
    }
    Release r;
    bool done;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        r = release_;
        // Already downloaded and checked.
        done = error.empty() && !r.version.empty() && readyVersion_ == r.version;
        if (done) state_ = State::Ready;
    }
    if (done) {
        changed();
        return;
    }
    const std::filesystem::path base = folder();
    if (error.empty()) {
        if (development_) error = "This is a development build, which doesn't update itself";
        else if (!newer(r.version)) error = "Firefin is up to date";
        else if (r.asset.empty() || r.url.empty()) error = "Firefin " + r.version + " has no download for this device";
        else if (r.checksumsUrl.empty()) error = "Firefin " + r.version + " has no checksums, so its download can't be checked";
        else if (base.empty()) error = "There's no folder to download to";
    }

    std::filesystem::path file;
    std::string expected;
    bool paused = false, stopped = false;
    if (error.empty()) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            state_ = State::Downloading;
            received_ = 0;
            percent_ = 0;
            error_.clear();
        }
        changed();

        // The hash the file must have, from the release's checksums.txt.
        HttpRequest req;
        req.url = r.checksumsUrl;
        req.headers = {{"User-Agent", "Firefin/" + current_}, {"Accept", "application/octet-stream"}};
        HttpResponse res;
        try {
            res = core_.http().send(req);
        } catch (const Error& e) {
            res.error = e.what();
        }
        if (!res.answered()) fail(ErrorCode::Network, "Couldn't reach GitHub" + (res.error.empty() ? "" : ": " + res.error));
        else if (!res.ok()) fail(ErrorCode::Http, "GitHub answered " + std::to_string(res.status) + " for the update's checksums");
        else if ((expected = updates::checksumFor(res.body, r.asset)).empty())
            fail(ErrorCode::Unsupported, "The release's checksums don't list " + r.asset);
    }
    if (error.empty()) {
        std::error_code ec;
        const std::filesystem::path dir = base / r.version;
        std::filesystem::create_directories(dir, ec);
        dropDownloads(r.version);
        file = dir / r.asset;
        const std::filesystem::path part = dir / (r.asset + ".part");
        if (ec) fail(ErrorCode::Internal, "Couldn't make the download folder: " + ec.message());
        // A whole file left there from before is checked like a fresh one.
        if (error.empty() && fileSize(file) > 0) std::filesystem::rename(file, part, ec);
        for (int attempt = 0; error.empty() && attempt < 2; ++attempt) {
            const bool resumed = fileSize(part) > 0;
            const Fetched got = fetch(r, part, manual, error, code);
            if (got == Fetched::Paused) paused = true;
            if (got == Fetched::Stopped) stopped = true;
            if (got != Fetched::Whole) break;
            const long long size = fileSize(part);
            const bool whole = (r.size <= 0 || size == r.size) && sha256File(part) == expected;
            if (whole) {
                std::filesystem::rename(part, file, ec);
                if (ec) fail(ErrorCode::Internal, "Couldn't keep the download: " + ec.message());
                break;
            }
            std::filesystem::remove(part, ec);
            // Carried on from an earlier piece that wasn't this file after all: once more, from the start.
            if (resumed && attempt == 0) {
                log::warn(kTag, "The download didn't match its checksum; starting it again");
                continue;
            }
            fail(ErrorCode::Parse, "The download didn't match the release's checksum");
        }
    }

    if (paused || stopped) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            state_ = State::Idle;
            paused_ = paused;
        }
        if (paused) log::info(kTag, "The download waits for Wi-Fi");
        if (!stopped) changed();
        return;
    }
    if (error.empty()) {
        core_.setSetting("updates.ready", Json{{"version", r.version}, {"file", file.string()}, {"sha256", expected}});
        {
            std::lock_guard<std::mutex> lock(mutex_);
            readyVersion_ = r.version;
            readyFile_ = file.string();
            readySha_ = expected;
            state_ = State::Ready;
        }
        log::info(kTag, "Firefin " + r.version + " is downloaded and checked: " + file.string());
    } else {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            // Shown whether it was asked for or made by itself (which tries again later).
            state_ = State::Failed;
            error_ = error;
            failCode_ = code;
        }
        log::warn(kTag, "The update wasn't downloaded: " + error);
    }
    changed();
}

// Reads the file into part, carrying on from what's already there. Whole: every byte is there (the checksum is
// the caller's to check).
Updates::Fetched Updates::fetch(const Release& r, const std::filesystem::path& part, bool manual, std::string& error,
                                ErrorCode& code) {
    const std::shared_ptr<StreamTransport> transport = core_.streamTransport();
    long long have = std::max<long long>(0, fileSize(part));
    std::error_code ec;
    if (r.size > 0 && have > r.size) {
        std::filesystem::remove(part, ec);
        have = 0;
    }
    int drops = 0;
    std::string why;
    std::vector<char> buf(256 * 1024);
    while (true) {
        if (r.size > 0 && have == r.size) return Fetched::Whole;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            if (stopping_) return Fetched::Stopped;
            if (drops > 0) {
                if (drops > kDrops) {
                    code = ErrorCode::Network;
                    error = "The download kept stopping" + (why.empty() ? std::string() : ": " + why);
                    return Fetched::Failed;
                }
                // A moment before carrying on, a little longer each time.
                cv_.wait_for(lock, std::chrono::milliseconds(core_.config_.retryDelayMs * drops),
                             [&] { return stopping_; });
                if (stopping_) return Fetched::Stopped;
            }
        }
        Headers headers{{"User-Agent", "Firefin/" + current_}, {"Accept", "application/octet-stream"}};
        if (have > 0) headers.emplace_back("Range", "bytes=" + std::to_string(have) + "-");
        StreamOpen o = transport->open(r.url, headers, have, kOpenTimeoutMs);
        if (o.status == 416) return Fetched::Whole;  // nothing after what's here
        if ((o.status != 200 && o.status != 206) || !o.source) {
            if (o.status >= 400 && o.status < 500) {
                code = ErrorCode::Http;
                error = "GitHub answered " + std::to_string(o.status) + " for the download";
                return Fetched::Failed;
            }
            why = o.status == 0 ? (o.error.empty() ? "no answer" : o.error) : "GitHub answered " + std::to_string(o.status);
            ++drops;
            continue;
        }
        // A server that ignores the range sends the file from its start.
        if (o.status == 200) have = 0;
        const long long total = r.size > 0 ? r.size : streamTotalSize(o.status, o.headers, have);
        std::ofstream out(part, std::ios::binary | (have > 0 ? std::ios::app : std::ios::trunc));
        if (!out) {
            code = ErrorCode::Internal;
            error = "Couldn't write the download to " + part.string();
            return Fetched::Failed;
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_) return Fetched::Stopped;
            reading_ = o.source.get();
            received_ = have;
        }
        bool ended = false, dropped = false, pause = false;
        long long sinceTold = 0;
        while (true) {
            const long long want = total > 0 ? std::min<long long>(static_cast<long long>(buf.size()), total - have)
                                             : static_cast<long long>(buf.size());
            if (want <= 0) {
                ended = true;
                break;
            }
            const long long got = o.source->read(buf.data(), static_cast<size_t>(want));
            if (got < 0) {
                dropped = true;
                break;
            }
            if (got == 0) {
                ended = true;
                break;
            }
            out.write(buf.data(), static_cast<std::streamsize>(got));
            if (!out) {
                code = ErrorCode::Internal;
                error = "Couldn't write the download (is the storage full?)";
                break;
            }
            have += got;
            sinceTold += got;
            drops = 0;
            bool tell = false;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (stopping_) break;
                received_ = have;
                const int percent = total > 0 ? static_cast<int>(have * 100 / total) : 0;
                if (percent != percent_ || (total <= 0 && sinceTold >= 2 * 1024 * 1024)) {
                    percent_ = percent;
                    sinceTold = 0;
                    tell = true;
                }
                // One started by itself stops when the phone goes onto mobile data, unless it's been asked for since.
                pause = !manual && !downloadAsked_ && core_.config_.platform == "android" && core_.metered_.load();
            }
            if (tell) changed();
            if (pause) break;
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            reading_ = nullptr;
        }
        o.source.reset();
        out.close();
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_) return Fetched::Stopped;
        }
        if (!error.empty()) return Fetched::Failed;
        if (pause) return Fetched::Paused;
        if (ended && (total <= 0 || have >= total)) return Fetched::Whole;
        // The connection dropped, or closed before the end: carry on from here.
        why = dropped ? "the connection dropped" : "the connection closed early";
        ++drops;
    }
}

} // namespace firefin
