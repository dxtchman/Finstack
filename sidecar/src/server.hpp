// The Sidecar's HTTP server: the old companion's addresses (docs/sidecar.md), so the phone works unchanged.
#pragma once

#include <map>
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
    // The natural voices: Chatterbox Turbo on the graphics card (Kokoro stays the fallback). Off when the files aren't
    // there.
    std::string chatterboxPython;  // a python with PyTorch and the chatterbox package (the old companion's venv)
    std::string chatterboxWorker;  // worker.py (default <dataDir>/chatterbox/worker.py)
    std::string chatterboxModel;   // Chatterbox Turbo's folder of model files
    std::string chatterboxVoices;  // the narrators' clips, one per voice (default <dataDir>/voices)
    std::map<std::string, std::string> chatterboxEnv;  // for the worker, e.g. HSA_OVERRIDE_GFX_VERSION
    int chatterboxPort = 8099;
};

// Serves until the process is stopped. Returns non-zero when it couldn't listen.
int serve(const Config& config);

} // namespace sidecar
