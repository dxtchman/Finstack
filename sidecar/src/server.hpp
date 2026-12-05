// The Sidecar's HTTP server: the old companion's addresses (docs/sidecar.md), so the phone works unchanged.
#pragma once

#include <string>

namespace sidecar {

struct Config {
    std::string host = "127.0.0.1";
    int port = 8097;
    std::string dataDir;        // caches, the sound map (default ~/.local/share/finstack-sidecar)
    std::string voiceModelDir;  // Kokoro's files (default <dataDir>/models/kokoro)
    std::string soundDir;       // where vectors.bin is (default <dataDir>/sound)
    std::string writerServer;   // a llama.cpp llama-server binary for the DJ's lines ("" = the phone's own lines)
    std::string writerModel;    // its GGUF model (the first part when split)
    int threads = 0;            // 0 = half the cores
    std::string clapDir;        // CLAP2's halves for the sound map (default <dataDir>/models/clap2)
    std::string separatorDir;   // the vocals model for Sing mode (default <dataDir>/models/roformer)
    std::string karaokeDir;     // Sing mode's finished stems (default <dataDir>/karaoke)
    std::string jellyfinDb;     // Jellyfin's library database, read only (default ~/jellyfin/config/data/jellyfin.db)
    std::string mediaFrom = "/media/";  // song paths as Jellyfin has them...
    std::string mediaTo;        // ...and where that folder is on this PC ("" = the same)
    std::string indexAt = "05:30";  // when new songs are mapped each night ("" = never)
};

// Serves until the process is stopped. Returns non-zero when it couldn't listen.
int serve(const Config& config);

} // namespace sidecar
