// The sound map: every song as a point in CLAP2's space, the phone's copy (vectors.bin), sentences turned into
// points on it (/sound/text), and the nightly indexing of new songs, as the old companion's sound.py did.
#pragma once

#include <atomic>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "clap.hpp"

namespace sidecar {

struct LibraryConfig {
    std::string jellyfinDb;  // Jellyfin's library database, read only
    std::string mediaFrom = "/media/";  // song paths as Jellyfin has them ...
    std::string mediaTo;     // ... and where that folder is on this PC
};

// A song Jellyfin knows: its id (32 lowercase hex), when it last changed, the file on this PC, its length.
struct LibrarySong {
    std::string id, modified, path;
    double seconds = 0;
};
std::vector<LibrarySong> librarySongs(const LibraryConfig& lib, std::string* error);
// One song's file on this PC by its id, or "".
std::string songFile(const LibraryConfig& lib, const std::string& id, double* seconds);

class SoundMap {
public:
    SoundMap(std::string dir, LibraryConfig lib, Clap& clap);

    std::string vectorsPath() const;
    bool hasProjection() const;
    // 256 numbers for each sentence (at most 16, 300 characters each), or nothing when it couldn't.
    std::optional<std::vector<std::vector<float>>> text(std::vector<std::string> sentences, std::string* problem);
    nlohmann::json status() const;

    // Maps songs that are new or changed, then writes vectors.bin. Blocking; one at a time.
    void index(int limit = 0);
    void stop() { stop_ = true; }
    bool indexing() const { return busy_; }
    // Rewrites vectors.bin from the index (the songs still in Jellyfin).
    bool exportVectors(std::string* error);

private:
    bool loadProjection();
    std::string dir_;
    LibraryConfig lib_;
    Clap& clap_;
    std::mutex m_;
    std::vector<float> proj_;  // 960 × 256
    std::atomic<bool> busy_{false}, stop_{false};
    std::atomic<int> done_{0}, todo_{0};
    std::string last_;
};

} // namespace sidecar
