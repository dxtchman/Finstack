// finstack-sidecar: the PC companion (docs/sidecar.md).
//
//   finstack-sidecar [--port 8097] [--host 127.0.0.1] [--data DIR] [--voices DIR] [--sound DIR]
//                    [--writer LLAMA_SERVER --writer-model MODEL.gguf] [--threads N]
//                    [--chatterbox-python PYTHON --chatterbox-model DIR --chatterbox-voices DIR]
//
// Settings can also come from ~/.config/finstack-sidecar/config.json (the same names without the dashes).
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include <nlohmann/json.hpp>

#include "server.hpp"

int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    sidecar::Config cfg;
    const char* home = std::getenv("HOME");
    const std::string h = home ? home : ".";
    cfg.dataDir = h + "/.local/share/finstack-sidecar";
    // Settings file first, then the command line over it.
    const fs::path settings = fs::path(h) / ".config/finstack-sidecar/config.json";
    if (fs::exists(settings)) {
        try {
            std::ifstream in(settings);
            const auto j = nlohmann::json::parse(in);
            cfg.host = j.value("host", cfg.host);
            cfg.port = j.value("port", cfg.port);
            cfg.dataDir = j.value("data", cfg.dataDir);
            cfg.voiceModelDir = j.value("voices", cfg.voiceModelDir);
            cfg.soundDir = j.value("sound", cfg.soundDir);
            cfg.writerServer = j.value("writer", cfg.writerServer);
            cfg.writerModel = j.value("writer-model", cfg.writerModel);
            cfg.threads = j.value("threads", cfg.threads);
            cfg.clapDir = j.value("clap", cfg.clapDir);
            cfg.separatorDir = j.value("separator", cfg.separatorDir);
            cfg.karaokeDir = j.value("karaoke", cfg.karaokeDir);
            cfg.jellyfinDb = j.value("jellyfin-db", cfg.jellyfinDb);
            cfg.mediaFrom = j.value("media-from", cfg.mediaFrom);
            cfg.mediaTo = j.value("media-to", cfg.mediaTo);
            cfg.indexAt = j.value("index-at", cfg.indexAt);
            cfg.chatterboxPython = j.value("chatterbox-python", cfg.chatterboxPython);
            cfg.chatterboxWorker = j.value("chatterbox-worker", cfg.chatterboxWorker);
            cfg.chatterboxModel = j.value("chatterbox-model", cfg.chatterboxModel);
            cfg.chatterboxVoices = j.value("chatterbox-voices", cfg.chatterboxVoices);
            cfg.chatterboxPort = j.value("chatterbox-port", cfg.chatterboxPort);
            if (j.contains("chatterbox-env") && j["chatterbox-env"].is_object())
                for (const auto& [k, v] : j["chatterbox-env"].items())
                    if (v.is_string()) cfg.chatterboxEnv[k] = v.get<std::string>();
        } catch (const std::exception& e) {
            std::cerr << settings << ": " << e.what() << "\n";
        }
    }
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string k = argv[i], v = argv[i + 1];
        if (k == "--port") cfg.port = std::stoi(v);
        else if (k == "--host") cfg.host = v;
        else if (k == "--data") cfg.dataDir = v;
        else if (k == "--voices") cfg.voiceModelDir = v;
        else if (k == "--sound") cfg.soundDir = v;
        else if (k == "--writer") cfg.writerServer = v;
        else if (k == "--writer-model") cfg.writerModel = v;
        else if (k == "--threads") cfg.threads = std::stoi(v);
        else if (k == "--karaoke") cfg.karaokeDir = v;
        else if (k == "--jellyfin-db") cfg.jellyfinDb = v;
        else if (k == "--media-to") cfg.mediaTo = v;
        else if (k == "--index-at") cfg.indexAt = v;
        else if (k == "--chatterbox-python") cfg.chatterboxPython = v;
        else if (k == "--chatterbox-model") cfg.chatterboxModel = v;
        else if (k == "--chatterbox-voices") cfg.chatterboxVoices = v;
        else {
            std::cerr << "Unknown option " << k << "\n";
            return 2;
        }
    }
    if (cfg.voiceModelDir.empty()) cfg.voiceModelDir = cfg.dataDir + "/models/kokoro";
    if (cfg.soundDir.empty()) cfg.soundDir = cfg.dataDir + "/sound";
    if (cfg.clapDir.empty()) cfg.clapDir = cfg.dataDir + "/models/clap2";
    if (cfg.separatorDir.empty()) cfg.separatorDir = cfg.dataDir + "/models/roformer";
    if (cfg.karaokeDir.empty()) cfg.karaokeDir = cfg.dataDir + "/karaoke";
    if (cfg.jellyfinDb.empty()) cfg.jellyfinDb = h + "/jellyfin/config/data/jellyfin.db";
    if (cfg.chatterboxWorker.empty()) cfg.chatterboxWorker = cfg.dataDir + "/chatterbox/worker.py";
    if (cfg.chatterboxVoices.empty()) cfg.chatterboxVoices = cfg.dataDir + "/voices";
    return sidecar::serve(cfg);
}
