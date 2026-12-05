// Sing mode's stems, as the old companion's karaoke.py made them: one Ogg Opus file per song with 4 channels (music
// left/right, vocals left/right), kept in the stems folder by the song's id. Songs not done yet are separated on the
// CPU (Separator), the one playing now first, then the one coming up.
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <string>
#include <thread>

#include <nlohmann/json.hpp>

#include "separator.hpp"
#include "soundmap.hpp"

namespace sidecar {

class Karaoke {
public:
    Karaoke(std::string dir, LibraryConfig lib, Separator& separator);
    ~Karaoke();

    // POST /karaoke/stems: {"item", "soon"} -> {"state": queued|working|done|error, "progress", "file"?, "error"?}.
    // status 404 when the song isn't on the server.
    nlohmann::json stems(const nlohmann::json& body, int& status);
    // A finished file by name ("<32 hex>.ogg"), or "".
    std::string file(const std::string& name) const;
    nlohmann::json status() const;

private:
    struct Job {
        std::string key, path;
        int priority = 1;
        long long order = 0;
        std::string state = "queued";
        double progress = 0;
        std::string error;
        std::chrono::steady_clock::time_point finished{};
    };
    void work();
    void run(Job& job);
    std::string dir_;
    LibraryConfig lib_;
    Separator& sep_;
    mutable std::mutex m_;
    std::condition_variable cv_;
    std::map<std::string, Job> jobs_;
    long long counter_ = 0;
    std::atomic<bool> quit_{false};
    std::string current_;
    std::thread worker_;
};

} // namespace sidecar
