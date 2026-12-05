#include "karaoke.hpp"

#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>

#include "media.hpp"

namespace sidecar {
namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {
std::string keyOf(std::string id) {
    std::string k;
    for (char c : id)
        if (c != '-') k += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (k.size() != 32) return {};
    for (char c : k)
        if (!std::isxdigit(static_cast<unsigned char>(c))) return {};
    return k;
}
Json reply(const std::string& state, double progress) {
    return Json{{"state", state}, {"progress", std::round(progress * 1000) / 1000}};
}
} // namespace

Karaoke::Karaoke(std::string dir, LibraryConfig lib, Separator& separator)
    : dir_(std::move(dir)), lib_(std::move(lib)), sep_(separator) {
    std::error_code ec;
    fs::create_directories(dir_, ec);
    worker_ = std::thread([this] { work(); });
}

Karaoke::~Karaoke() {
    quit_ = true;
    cv_.notify_all();
    if (worker_.joinable()) worker_.join();
}

std::string Karaoke::file(const std::string& name) const {
    if (name.size() != 36 || name.substr(32) != ".ogg" || keyOf(name.substr(0, 32)) != name.substr(0, 32)) return {};
    const fs::path p = fs::path(dir_) / name;
    std::error_code ec;
    return fs::exists(p, ec) ? p.string() : std::string();
}

Json Karaoke::status() const {
    std::lock_guard<std::mutex> g(m_);
    int queued = 0;
    for (const auto& [k, j] : jobs_)
        if (j.state == "queued" || j.state == "working") queued++;
    return Json{{"current", current_}, {"queue", queued}, {"cache", dir_}, {"model", sep_.available()}};
}

Json Karaoke::stems(const Json& body, int& status) {
    status = 200;
    const std::string key = keyOf(body.value("item", std::string()));
    if (key.empty()) {
        status = 400;
        return Json{{"detail", "which song?"}};
    }
    const int priority = body.value("soon", false) ? 1 : 0;
    const fs::path done = fs::path(dir_) / (key + ".ogg");
    std::error_code ec;
    if (fs::exists(done, ec)) {
        fs::last_write_time(done, fs::file_time_type::clock::now(), ec);  // keeps it among the recently used
        Json r = reply("done", 1.0);
        r["file"] = "file/" + key + ".ogg" + (fs::exists(fs::path(dir_) / (key + ".r1"), ec) ? "?v=r1" : "");
        return r;
    }
    std::unique_lock<std::mutex> g(m_);
    if (auto it = jobs_.find(key); it != jobs_.end()) {
        Job& j = it->second;
        if (j.state == "error") {
            if (std::chrono::steady_clock::now() - j.finished < std::chrono::minutes(10)) {
                Json r = reply("error", j.progress);
                r["error"] = j.error.substr(0, 200);
                return r;
            }
            jobs_.erase(it);
        } else {
            if (priority < j.priority) j.priority = priority;  // the song coming up is now playing
            return reply(j.state, j.progress);
        }
    }
    g.unlock();
    double seconds = 0;
    const std::string path = songFile(lib_, key, &seconds);
    if (path.empty() || !fs::exists(path, ec)) {
        status = 404;
        return Json{{"detail", "song not found on the server"}};
    }
    if (!sep_.available()) {
        Json r = reply("error", 0);
        r["error"] = sep_.problem().empty() ? "the vocals model isn't installed" : sep_.problem();
        return r;
    }
    g.lock();
    Job j;
    j.key = key;
    j.path = path;
    j.priority = priority;
    j.order = counter_++;
    jobs_[key] = j;
    cv_.notify_all();
    return reply("queued", 0);
}

void Karaoke::work() {
    while (!quit_) {
        std::string key;
        {
            std::unique_lock<std::mutex> g(m_);
            cv_.wait_for(g, std::chrono::seconds(30), [this] {
                if (quit_) return true;
                for (const auto& [k, j] : jobs_)
                    if (j.state == "queued") return true;
                return false;
            });
            if (quit_) return;
            const Job* best = nullptr;
            for (const auto& [k, j] : jobs_)
                if (j.state == "queued" && (!best || j.priority < best->priority || (j.priority == best->priority && j.order < best->order)))
                    best = &j;
            // Forget finished ones after a while.
            for (auto it = jobs_.begin(); it != jobs_.end();)
                if ((it->second.state == "done" || it->second.state == "error") &&
                    std::chrono::steady_clock::now() - it->second.finished > std::chrono::minutes(30))
                    it = jobs_.erase(it);
                else
                    ++it;
            if (!best) continue;
            key = best->key;
            jobs_[key].state = "working";
            current_ = key + ".ogg";
        }
        Job copy;
        {
            std::lock_guard<std::mutex> g(m_);
            copy = jobs_[key];
        }
        run(copy);
        std::lock_guard<std::mutex> g(m_);
        Job& j = jobs_[key];
        j.state = copy.state;
        j.error = copy.error;
        j.progress = copy.state == "done" ? 1.0 : j.progress;
        j.finished = std::chrono::steady_clock::now();
        current_.clear();
    }
}

void Karaoke::run(Job& job) {
    const auto t0 = std::chrono::steady_clock::now();
    std::string error;
    auto mix = media::decode(job.path, Separator::kRate, 2, 0, 0, &error);
    if (mix.size() < static_cast<size_t>(Separator::kRate) * 2 * 2) {
        job.state = "error";
        job.error = error.empty() ? "the song couldn't be read" : error;
        return;
    }
    const auto vocals = sep_.vocals(mix, [this, &job](double p) {
        std::lock_guard<std::mutex> g(m_);
        jobs_[job.key].progress = p;
    });
    if (vocals.empty()) {
        job.state = "error";
        job.error = sep_.problem();
        return;
    }
    // The music is the song minus the vocals, so the two always add back up to the song.
    std::vector<float> music(mix.size());
    for (size_t i = 0; i < mix.size() && i < vocals.size(); i++) music[i] = mix[i] - vocals[i];
    const fs::path part = fs::path(dir_) / (job.key + ".part.ogg");
    if (!media::writeStems(part.string(), music, vocals, Separator::kRate, 256, &error)) {
        std::error_code ec;
        fs::remove(part, ec);
        job.state = "error";
        job.error = error;
        return;
    }
    std::error_code ec;
    fs::rename(part, fs::path(dir_) / (job.key + ".ogg"), ec);
    std::ofstream(fs::path(dir_) / (job.key + ".r1")).put('\n');
    job.state = ec ? "error" : "done";
    if (ec) job.error = ec.message();
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::cerr << "karaoke: " << job.key << " (" << mix.size() / 2 / Separator::kRate << " s of song) in " << secs << " s\n";
}

} // namespace sidecar
