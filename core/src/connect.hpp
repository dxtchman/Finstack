#pragma once

// Connect: the user's other devices (what each is playing, controlling them, carrying playback over) and this app
// as one that others can control. One per core.
//
// A thread of its own keeps a socket open to each Jellyfin (and Emby) server while the app listens: the server
// sends the commands other devices give this one there, and (while a screen shows the devices) its live list of
// sessions. Without a socket's news the list is asked for now and then, only while something shows it.
#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "finstack/json.hpp"
#include "finstack/model.hpp"
#include "finstack/playback.hpp"
#include "finstack/socket.hpp"

namespace finstack {

class Core;

class Connect {
public:
    explicit Connect(Core& core);
    ~Connect();
    Connect(const Connect&) = delete;
    Connect& operator=(const Connect&) = delete;

    // Keep the sockets open (on), or only while something plays here and for a while after (off).
    void listen(bool on);
    // A screen shows the devices: keep the list fresh (fast: the devices sheet is open).
    void watch(bool on, bool fast);
    // Every device: this one first, then the others with what they're playing. refresh asks the servers now.
    Json devices(bool refresh);
    // One device's session, asked for again (it's about to be taken over or sent something).
    std::optional<RemoteSession> session(const std::string& accountId, const std::string& sessionId);
    // A command went to a device: shows its effect at once and asks again shortly.
    void commanded(const std::string& accountId, const std::string& sessionId, const std::string& command,
                   int64_t positionMs);
    // An account was added or removed: its socket opens or closes now rather than at the next turn.
    void accountsChanged();
    // Where a device is in its song now (its last report plus the time since, while it plays).
    static int64_t positionNow(const RemoteSession& s);
    // The sockets and what's been heard, for connect.status.
    Json status();

private:
    using Clock = std::chrono::steady_clock;

    // What's known of one server's sessions.
    struct Known {
        std::string serverName;
        std::vector<RemoteSession> sessions;
        bool fetched = false;
        Clock::time_point fetchedAt{};
        std::string error;
    };
    // One server's socket; only the thread touches these.
    struct Line {
        std::unique_ptr<Socket> socket;
        int generation = 0;
        bool open = false;
        bool unsupported = false;     // the server has no socket
        int failures = 0;
        Clock::time_point retryAt{};
        Clock::time_point openedAt{}, heardAt{}, sentAt{};
        int keepAliveSec = 30;
        bool sessionsOn = false;      // asked for the live list of sessions
        bool sessionsRefused = false; // the server dropped the socket when asked: the list is polled instead
        Clock::time_point sessionsAskedAt{}, sessionsHeardAt{};
        std::string why;              // the last reason it closed
    };
    struct Message {
        std::string accountId;
        int generation = 0;
        SocketEvent event = SocketEvent::Text;
        std::string text;
    };

    void ensureThread();
    void wake();
    void run();
    bool wantLines(Clock::time_point now);
    void keepLines(std::map<std::string, Line>& lines, bool want, Clock::time_point now);
    void openLine(const std::string& accountId, Line& line, Clock::time_point now);
    void handle(std::map<std::string, Line>& lines, const Message& m, Clock::time_point now);
    void heard(const std::string& accountId, Line& line, const std::string& text, Clock::time_point now);
    void setSessionsFeed(Line& line, bool on);
    void fetch(const std::string& accountId);
    void fetchAll();
    void store(const std::string& accountId, const std::string& serverName, std::vector<RemoteSession> sessions);
    void changed();
    Json devicesLocked();

    Core& core_;

    // The thread's wake-ups: socket news, and changes asked for (guarded by wakeMutex_).
    std::mutex wakeMutex_;
    std::condition_variable wakeCv_;
    std::deque<Message> inbox_;
    bool woken_ = false;
    bool stopping_ = false;
    std::thread thread_;

    // What's known and wanted (guarded by mutex_).
    std::mutex mutex_;
    std::map<std::string, Known> known_;
    bool listening_ = false;      // connect.listen was ever called
    bool always_ = false;         // keep the sockets open even when nothing plays
    bool watching_ = false;
    bool fast_ = false;
    std::optional<Clock::time_point> refreshAt_;
    Clock::time_point playedAt_{};  // the last time something played here
    Clock::time_point emittedAt_{};
    std::string lastEmitted;
    Json status_ = Json::object();  // the sockets, as last seen by the thread
};

} // namespace finstack
