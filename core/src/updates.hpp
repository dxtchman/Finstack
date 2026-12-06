#pragma once

// In-app updates: the newest release on GitHub is asked for a few times a day, this platform's file is downloaded
// to the data folder and checked against the release's checksums.txt, and the app is told it's ready. Putting it in
// place is the app's part (the phone's package installer, the AppImage replacing itself, the Mac bundle swapped).
// One per core. Nothing is asked of GitHub until the app says it's up (app.update.start) or asks (app.update.check).
#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "firefin/error.hpp"
#include "firefin/json.hpp"
#include "firefin/stream.hpp"

namespace firefin {

class Core;

namespace updates {

// "v0.1.123" or "0.1.123" as numbers; empty when it isn't dotted numbers ("0.2.0-beta1", "android-preview").
std::vector<int> parseVersion(const std::string& text);
// Below, equal or above zero as a is older than, the same as or newer than b ("0.1.9" is older than "0.1.10").
int compareVersions(const std::vector<int>& a, const std::vector<int>& b);
// A build made by hand rather than by CI: its last number is 0 ("0.1.0"), or it isn't a version at all.
bool isDevelopmentVersion(const std::string& version);
// The release file for a platform: Firefin-<version>.apk, Firefin-x86_64.AppImage, Firefin-mac.zip; "" for others.
std::string assetName(const std::string& platform, const std::string& version);
// A file's SHA-256 from checksums.txt ("<64 hex digits>  <file name>" a line), in lower case; "" when it isn't there.
std::string checksumFor(const std::string& checksums, const std::string& fileName);
// Only https from GitHub's release hosts (github.com and its *.githubusercontent.com file servers).
bool isReleaseUrl(const std::string& url);

} // namespace updates

class Updates {
public:
    explicit Updates(Core& core);
    ~Updates();
    Updates(const Updates&) = delete;
    Updates& operator=(const Updates&) = delete;

    // The app is up. selfUpdate: it can put a downloaded update in place itself (why: what to say when it can't).
    // From here the core checks and downloads by itself while updates.auto is on.
    Json start(bool selfUpdate, const std::string& why);
    // Asks GitHub now. Throws when it can't be reached or its answer can't be read.
    Json check();
    // Downloads the update the last check found (checking first when there was none). wait: until it's done.
    Json download(bool wait);
    Json status();
    // The app showed its "ready" banner: it isn't offered again for this version.
    Json offered();
    // The app couldn't use the download (not what it should be): it's deleted, and the state is failed with why.
    Json discard(const std::string& why);
    // updates.auto changed, or the phone's network did.
    void wake();

private:
    // A release as the last check found it.
    struct Release {
        std::string version;       // "0.1.123"; "" when nothing is known
        std::string notes;
        std::string page;          // its page on GitHub
        std::string asset;         // this platform's file; "" when the release has none
        std::string url;           // where the file is
        std::string checksumsUrl;  // checksums.txt
        long long size = 0;
    };
    enum class State { Idle, Checking, Downloading, Ready, Failed };
    // How a download's reading ended: every byte is there, it failed, the core is closing, or it waits for Wi-Fi.
    enum class Fetched { Whole, Failed, Stopped, Paused };

    void run();
    void autoTurn();
    void doCheck(bool manual);
    void doDownload(bool manual);
    Fetched fetch(const Release& r, const std::filesystem::path& part, bool manual, std::string& error,
                  ErrorCode& code);
    void restoreReady();
    void dropDownloads(const std::string& keepVersion);
    void loadSaved();
    void ensureLoaded();
    void ensureThread();
    bool autoOn();
    bool newer(const std::string& version) const;
    std::filesystem::path folder() const;
    Json statusLocked() const;
    void changed();
    static Json toJson(const Release& r);
    static Release releaseFromJson(const Json& j, const std::string& platform);

    Core& core_;
    const std::string current_;
    const bool development_;
    const long long everySec_;

    std::once_flag loadOnce_;
    std::mutex mutex_;                 // guards everything below
    std::condition_variable cv_;
    std::thread thread_;
    bool stopping_ = false;
    bool started_ = false;             // the app said it's up: checks are made by themselves from here
    bool woken_ = false;
    bool selfUpdate_ = false;
    std::string why_;
    State state_ = State::Idle;
    Release release_;
    long long checkedAt_ = 0;          // seconds since 1970
    std::string error_;
    ErrorCode failCode_ = ErrorCode::Internal;  // what kind of failure error_ is
    long long received_ = 0;
    int percent_ = 0;
    std::string readyVersion_, readyFile_, readySha_;
    std::string restoreVersion_;       // a download kept from the last run, to be checked again before it's ready
    std::string updatedTo_;            // this start is the first on a newer version: said once
    std::string offered_;              // the version the app's banner was last shown for
    std::string skipped_;              // a version whose download the app couldn't use: not fetched again by itself
    bool downloadAsked_ = false;
    bool working_ = false;             // a check or a download is running
    bool paused_ = false;              // the last download stopped to wait for Wi-Fi
    long long dueAt_ = 0;              // when the thread next looks by itself
    long long retryAt_ = 0;            // after an automatic turn failed: not before this
    ByteSource* reading_ = nullptr;    // the download's open read, to stop it
};

} // namespace firefin
