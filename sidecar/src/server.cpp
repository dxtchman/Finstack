#include "server.hpp"

#include <httplib.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <optional>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <regex>
#include <thread>

#include <csignal>
#include <pthread.h>
#include <spawn.h>
#include <sys/wait.h>

#include "audio.hpp"
#include "clap.hpp"
#include "karaoke.hpp"
#include "separator.hpp"
#include "soundmap.hpp"
#include "voices.hpp"

#include <ctime>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

extern char** environ;

namespace sidecar {
namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {

std::string fnvHex(const std::string& s) {
    uint64_t h = 1469598103934665603ull;
    for (unsigned char c : s) h = (h ^ c) * 1099511628211ull;
    char buf[20];
    std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(h));
    return buf;
}

// How each mood sounds: the pace of the voice and how loud it's levelled. The words do most of the work (the writer
// and the phone's lines); this only nudges the delivery, so it costs nothing.
struct MoodSound {
    float speed;
    double lufs;
};
MoodSound moodSound(const std::string& mood) {
    if (mood == "hype") return {1.12f, -14.0};
    if (mood == "angry") return {1.08f, -14.5};
    if (mood == "sassy") return {1.04f, -15.5};
    if (mood == "funny") return {1.06f, -15.5};
    if (mood == "chill") return {0.93f, -17.0};
    if (mood == "sad") return {0.87f, -18.0};
    return {1.0f, -16.0};
}

// What the writer is told for each mood, on top of the DJ's usual rules.
std::string moodRule(const std::string& mood) {
    if (mood == "hype") return "Mood: hyped. High energy and excited, short punchy sentences, an exclamation or two.";
    if (mood == "chill") return "Mood: chill. Relaxed, low-key and unhurried, like a late-night radio host.";
    if (mood == "sassy") return "Mood: sassy. Cheeky, a little smug, teasing the listener kindly about their taste.";
    if (mood == "angry")
        return "Mood: grumpy. Comically irritated and blunt, like a DJ who'd rather be anywhere else. Never insult the "
               "listener or the artist; the joke is the DJ's bad mood.";
    if (mood == "sad") return "Mood: melancholy. Soft, wistful and a little sighing, but still kind.";
    if (mood == "funny") return "Mood: funny. A light joke or a bit of wordplay, without inventing any facts.";
    return "";
}

std::string readFile(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

// ---------------------------------------------------------------- the DJ's line writer

/**
 * The DJ's lines in a natural voice of words: llama.cpp's llama-server with a small instruct model, started on demand
 * and stopped after eight quiet minutes. Every line it writes is checked against the facts it was given; when in
 * doubt the phone's own line is used, so the DJ never says something untrue.
 */
class Writer {
public:
    Writer(std::string server, std::string model) : server_(std::move(server)), model_(std::move(model)) {}
    ~Writer() { stop(); }

    bool configured() const { return !server_.empty() && !model_.empty() && fs::exists(server_) && fs::exists(model_); }
    bool running() const { return pid_ > 0; }

    // The line to say: the model's when it passes the checks, else the draft. ai = the model wrote it.
    std::pair<std::string, bool> write(const Json& body) {
        const std::string draft = body.value("draft", std::string());
        if (!configured()) return {draft, false};
        std::lock_guard<std::mutex> g(m_);
        if (!ensureLocked()) return {draft, false};
        last_ = std::chrono::steady_clock::now();
        Json facts = body.value("facts", Json::object());
        if (facts.value("this_line_is", std::string()).find("opening") == std::string::npos) facts.erase("listener");
        const int maxChars = body.value("max_chars", 180);
        const std::string mood = body.value("mood", facts.value("mood", std::string("normal")));
        facts.erase("mood");
        const std::string factsText = facts.dump();
        std::string system = systemPrompt(maxChars);
        if (const std::string rule = moodRule(mood); !rule.empty()) system += "\n" + rule;
        Json messages = Json::array();
        messages.push_back({{"role", "system"}, {"content", system}});
        messages.push_back({{"role", "user"}, {"content", "Facts (JSON):\n" + std::string(kExample1Facts)}});
        messages.push_back({{"role", "assistant"}, {"content", kExample1Line}});
        messages.push_back({{"role", "user"}, {"content", "Facts (JSON):\n" + std::string(kExample2Facts)}});
        messages.push_back({{"role", "assistant"}, {"content", kExample2Line}});
        messages.push_back({{"role", "user"}, {"content", "Facts (JSON):\n" + factsText +
                                                              "\n\nA plain version for reference (say it better: more personality, same facts):\n" + draft}});
        httplib::Client client("127.0.0.1", kPort);
        client.set_read_timeout(60, 0);
        for (int attempt = 0; attempt < 3; attempt++) {
            Json req{{"messages", messages}, {"temperature", 0.65}, {"top_p", 0.9}, {"max_tokens", 110}, {"stream", false}};
            auto res = client.Post("/v1/chat/completions", req.dump(), "application/json");
            if (!res || res->status != 200) continue;
            try {
                const std::string line = Json::parse(res->body)["choices"][0]["message"]["content"].get<std::string>();
                if (auto ok = check(line, factsText + " " + draft, maxChars, body.value("next_title", std::string()),
                                    body.value("next_artist", std::string()), factsText.find("asked") != std::string::npos))
                    return {*ok, true};
            } catch (const std::exception&) {
            }
        }
        return {draft, false};
    }

    void stopIfIdle(std::chrono::seconds idle) {
        std::lock_guard<std::mutex> g(m_);
        if (pid_ > 0 && std::chrono::steady_clock::now() - last_ > idle) stopLocked();
    }
    void stop() {
        std::lock_guard<std::mutex> g(m_);
        stopLocked();
    }

private:
    static constexpr int kPort = 8098;
    static constexpr const char* kExample1Facts =
        R"({"this_line_is":"the intro of a new set","when":"your Friday night","set":{"kind":"rediscover","name":"Rediscover"},"next":{"title":"Ain't It Fun","artist":"Paramore","months_since_you_last_played_it":9,"times_you_played_it":41}})";
    static constexpr const char* kExample1Line =
        "Nine months since you've had this one on, and you played it forty-one times before that. Let's fix that. Here's Ain't It Fun by Paramore.";
    static constexpr const char* kExample2Facts =
        R"({"this_line_is":"a quick comment between two songs in a set","set":{"kind":"fresh","name":"Fresh Finds"},"next":{"title":"Midnight City","artist":"M83","you_have_never_played_it":true,"released_in":2011},"just_played":{"title":"Electric Feel","artist":"MGMT"}})";
    static constexpr const char* kExample2Line =
        "That was MGMT. This next one's from 2011 and you've somehow never played it. Midnight City, by M83.";

    static std::string systemPrompt(int maxChars) {
        return "You are the radio DJ of Finstack, hosting one listener's personal music stream: warm, quick, a little playful, "
               "never cheesy or over the top. Write exactly what the DJ says out loud next.\n"
               "Rules:\n"
               "- Use ONLY the facts given. Never invent facts, numbers, dates, places, awards, stories or opinions about the artist.\n"
               "- Work in one specific fact that makes it personal or interesting. Don't list every fact.\n"
               "- 1 to 3 short spoken sentences, under " + std::to_string(maxChars) +
               " characters in total. Contractions, natural rhythm, like talking to a friend.\n"
               "- End by introducing the next song the way people say it out loud: 'Numb by Linkin Park', 'here's Linkin Park "
               "with Numb', 'this is Numb'. Never write 'Title - Artist'.\n"
               "- Only say 'got it' if the line answers something the listener asked for. Don't greet unless it's the opening line.\n"
               "- Never start with 'Alright', 'Okay', 'So' or 'Got it'.\n"
               "- 'months since you last played it' means when they last listened, not when it came out. 'released_in' is when "
               "the song came out; 'year_you_played_it_most' is when they played it.\n"
               "- No emojis, hashtags, quotes, stage directions or sound effects. At most one [chuckle], only if something is "
               "genuinely funny.\n"
               "- Never talk about being a program or a model. Output only the spoken line.";
    }

    // The old companion's checks: cleaned up, or nothing when it breaks a rule.
    static std::optional<std::string> check(std::string line, const std::string& known, int maxChars,
                                            const std::string& nextTitle, const std::string& nextArtist, bool asked) {
        for (char& c : line)
            if (c == '\n' || c == '"') c = ' ';
        line = std::regex_replace(line, std::regex(R"(\*[^*]*\*)"), " ");
        int tags = 0;
        std::string out;
        static const std::regex tag(R"(\[([a-z]+)\])");
        for (std::sregex_iterator it(line.begin(), line.end(), tag), end; it != end; ++it) {
            const std::string t = (*it)[1];
            if (t == "chuckle" || t == "laugh") tags++;
        }
        if (tags > 1) return std::nullopt;
        line = std::regex_replace(line, std::regex(R"(\[(?!chuckle\]|laugh\])[^\]]*\])"), " ");
        line = std::regex_replace(line, std::regex(R"(\s+)"), " ");
        while (!line.empty() && line.front() == ' ') line.erase(0, 1);
        while (!line.empty() && line.back() == ' ') line.pop_back();
        if (line.size() < 15 || static_cast<int>(line.size()) > maxChars + 40) return std::nullopt;
        std::string l = line;
        for (char& c : l) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        for (const char* bad : {"#", "@", "http", "www.", "as an a.i", "language model"})
            if (l.find(bad) != std::string::npos) return std::nullopt;
        for (const char* dash : {" - ", " \xE2\x80\x93 ", " \xE2\x80\x94 "})
            if (line.find(dash) != std::string::npos) return std::nullopt;
        for (const char* start : {"alright", "okay", "ok ", "ok,", "so ", "so,", "got it"})
            if (l.rfind(start, 0) == 0) return std::nullopt;
        if (!asked && l.find("got it") != std::string::npos) return std::nullopt;
        for (unsigned char c : line)
            if (c == 0xF0) return std::nullopt;  // four-byte characters: emoji
        // Every number in the line has to be one it was given.
        std::string knownDigits = known;
        knownDigits.erase(std::remove(knownDigits.begin(), knownDigits.end(), ','), knownDigits.end());
        std::string bare = line;
        bare.erase(std::remove(bare.begin(), bare.end(), ','), bare.end());
        static const std::regex digits(R"(\d+)");
        for (std::sregex_iterator it(bare.begin(), bare.end(), digits), end; it != end; ++it)
            if (knownDigits.find(it->str()) == std::string::npos) return std::nullopt;
        if (!nextTitle.empty() || !nextArtist.empty()) {
            const auto norm = [](std::string s) {
                std::string o;
                for (unsigned char c : s)
                    if (std::isalnum(c)) o += static_cast<char>(std::tolower(c));
                return o;
            };
            const std::string n = norm(line);
            if ((nextTitle.empty() || n.find(norm(nextTitle)) == std::string::npos) &&
                (nextArtist.empty() || n.find(norm(nextArtist)) == std::string::npos))
                return std::nullopt;
        }
        return line;
    }

    bool ensureLocked() {
        httplib::Client client("127.0.0.1", kPort);
        client.set_connection_timeout(1, 0);
        if (pid_ > 0) {
            if (auto r = client.Get("/health"); r && r->status == 200) return true;
            stopLocked();
        }
        // Start it: every layer on the graphics card when there is one (Vulkan), a short context.
        std::vector<std::string> args = {server_, "-m", model_, "--host", "127.0.0.1", "--port", std::to_string(kPort),
                                         "-ngl", "99", "-c", "4096", "--parallel", "1", "--no-webui"};
        std::vector<char*> argv;
        for (auto& a : args) argv.push_back(a.data());
        argv.push_back(nullptr);
        pid_t pid = 0;
        if (posix_spawn(&pid, server_.c_str(), nullptr, nullptr, argv.data(), environ) != 0) return false;
        pid_ = pid;
        for (int i = 0; i < 180; i++) {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            if (auto r = client.Get("/health"); r && r->status == 200) return true;
            int status = 0;
            if (waitpid(pid_, &status, WNOHANG) == pid_) {
                pid_ = 0;
                return false;
            }
        }
        stopLocked();
        return false;
    }

    void stopLocked() {
        if (pid_ <= 0) return;
        kill(pid_, SIGTERM);
        for (int i = 0; i < 50; i++) {
            int status = 0;
            if (waitpid(pid_, &status, WNOHANG) == pid_) {
                pid_ = 0;
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        kill(pid_, SIGKILL);
        waitpid(pid_, nullptr, 0);
        pid_ = 0;
    }

    std::string server_, model_;
    std::mutex m_;
    pid_t pid_ = 0;
    std::chrono::steady_clock::time_point last_{};
};

} // namespace

int serve(const Config& cfg) {
    // SIGTERM / SIGINT (systemd stopping it, Ctrl+C) end the server cleanly, so the writer's llama-server goes too.
    // Blocked in every thread; one thread waits for them.
    sigset_t stopSignals;
    sigemptyset(&stopSignals);
    sigaddset(&stopSignals, SIGTERM);
    sigaddset(&stopSignals, SIGINT);
    pthread_sigmask(SIG_BLOCK, &stopSignals, nullptr);
    const unsigned cores = std::max(1u, std::thread::hardware_concurrency());
    const int threads = cfg.threads > 0 ? cfg.threads : static_cast<int>(std::max(1u, cores / 2));
    VoiceEngine voice(cfg.voiceModelDir, threads);
    Writer writer(cfg.writerServer, cfg.writerModel);
    const LibraryConfig lib{cfg.jellyfinDb, cfg.mediaFrom, cfg.mediaTo};
    Clap clap(cfg.clapDir, threads);
    SoundMap sound(cfg.soundDir, lib, clap);
    Separator separator(cfg.separatorDir, threads);
    Karaoke karaoke(cfg.karaokeDir, lib, separator);
    std::thread indexer;
    // Maps new songs in the background, gently (the lowest CPU priority), then rewrites vectors.bin.
    const auto startIndexing = [&]() {
        if (sound.indexing() || !clap.available()) return false;
        if (indexer.joinable()) indexer.join();
        indexer = std::thread([&] {
            setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), 19);
            sound.index();
        });
        return true;
    };
    const fs::path cache = fs::path(cfg.dataDir) / "cache";
    std::error_code ec;
    fs::create_directories(cache, ec);

    // A voice's version: when the model changes, lines saved in the old one aren't used.
    const auto voiceVersion = [&]() -> long long {
        for (const char* f : {"model.int8.onnx", "model.onnx"}) {
            const fs::path p = fs::path(cfg.voiceModelDir) / f;
            if (fs::exists(p, ec))
                return std::chrono::duration_cast<std::chrono::seconds>(
                           std::chrono::clock_cast<std::chrono::system_clock>(fs::last_write_time(p, ec)).time_since_epoch())
                    .count();
        }
        return 0;
    };

    httplib::Server http;
    http.Get("/", [&](const httplib::Request&, httplib::Response& res) {
        std::string html = "<!doctype html><meta charset=utf-8><title>Finstack Sidecar</title>"
                           "<body style='font-family:sans-serif;background:#0b0d14;color:#eee;padding:24px'>"
                           "<h1>Finstack Sidecar</h1><p>Voices: ";
        html += voice.available() ? (voice.loaded() ? "loaded" : "ready") : ("not ready (" + voice.problem() + ")");
        html += "</p><p>DJ lines: ";
        html += writer.configured() ? (writer.running() ? "running" : "ready") : "the phone's own lines";
        html += "</p></body>";
        res.set_content(html, "text/html; charset=utf-8");
    });
    http.Get("/health", [&](const httplib::Request&, httplib::Response& res) {
        Json j{{"ok", true}, {"loaded", voice.loaded()}, {"voices", voice.available()}, {"voiceProblem", voice.problem()},
               {"writer", writer.configured()}, {"writerRunning", writer.running()}};
        res.set_content(j.dump(), "application/json");
    });
    http.Get("/voices", [&](const httplib::Request&, httplib::Response& res) {
        Json list = Json::array();
        const long long v = voiceVersion();
        if (voice.available())
            for (const auto& x : kokoroVoices()) list.push_back({{"id", x.id}, {"name", x.name}, {"v", v}});
        res.set_content(Json{{"voices", list}}.dump(), "application/json");
    });
    http.Post("/warm", [&](const httplib::Request&, httplib::Response& res) {
        const bool was = voice.loaded();
        std::thread([&voice] { voice.warm(); }).detach();
        res.set_content(Json{{"ok", true}, {"loaded", was}}.dump(), "application/json");
    });
    http.Post("/speak", [&](const httplib::Request& req, httplib::Response& res) {
        Json body;
        try {
            body = Json::parse(req.body);
        } catch (const std::exception&) {
            res.status = 422;
            return;
        }
        std::string text = body.value("text", std::string());
        const std::string voiceId = body.value("voice", std::string("heart"));
        const std::string mood = body.value("mood", std::string("normal"));
        const MoodSound sound = moodSound(mood);
        if (text.empty()) {
            res.status = 422;
            return;
        }
        if (text.size() > 900) text.resize(900);
        if (!voice.available()) {
            res.status = 503;
            res.set_content(voice.problem(), "text/plain");
            return;
        }
        // Lines already made come straight from the disk.
        const fs::path file = cache / (fnvHex("kokoro1|" + voiceId + "|" + mood + "|" + std::to_string(voiceVersion()) + "|" + text) + ".wav");
        if (fs::exists(file, ec)) {
            res.set_content(readFile(file), "audio/wav");
            return;
        }
        const auto t0 = std::chrono::steady_clock::now();
        auto samples = voice.say(text, voiceId, sound.speed, sound.lufs);
        if (samples.empty()) {
            res.status = 503;
            res.set_content(voice.problem(), "text/plain");
            return;
        }
        const std::string wav = audio::wav(samples, VoiceEngine::kRate);
        {
            std::ofstream out(file, std::ios::binary);
            out.write(wav.data(), static_cast<std::streamsize>(wav.size()));
        }
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        std::cerr << "speak: " << text.size() << " chars in " << ms << " ms (" << samples.size() / VoiceEngine::kRate << " s)\n";
        res.set_content(wav, "audio/wav");
    });
    http.Post("/dj/write", [&](const httplib::Request& req, httplib::Response& res) {
        Json body;
        try {
            body = Json::parse(req.body);
        } catch (const std::exception&) {
            res.status = 422;
            return;
        }
        auto [line, wrote] = writer.write(body);
        res.set_content(Json{{"line", line}, {"ai", wrote}}.dump(), "application/json");
    });
    // The sound map: the file as it is; sentences turned into vectors come with the CLAP text model.
    http.Get("/sound/vectors", [&](const httplib::Request&, httplib::Response& res) {
        const fs::path p = fs::path(cfg.soundDir) / "vectors.bin";
        if (!fs::exists(p, ec)) {
            res.status = 404;
            res.set_content("the sound map isn't made yet", "text/plain");
            return;
        }
        const auto size = fs::file_size(p, ec);
        const auto mtime = std::chrono::duration_cast<std::chrono::seconds>(
                               std::chrono::clock_cast<std::chrono::system_clock>(fs::last_write_time(p, ec)).time_since_epoch())
                               .count();
        res.set_header("ETag", "\"" + std::to_string(mtime) + "-" + std::to_string(size) + "\"");
        res.set_content(readFile(p), "application/octet-stream");
    });
    http.Post("/sound/text", [&](const httplib::Request& req, httplib::Response& res) {
        std::vector<std::string> texts;
        try {
            for (const auto& t : Json::parse(req.body).value("texts", Json::array()))
                if (t.is_string()) texts.push_back(t.get<std::string>());
        } catch (const std::exception&) {
            res.status = 422;
            return;
        }
        std::string problem;
        const auto vecs = sound.text(texts, &problem);
        if (!vecs) {
            res.status = sound.hasProjection() ? 503 : 404;
            res.set_content(Json{{"detail", problem}}.dump(), "application/json");
            return;
        }
        res.set_content(Json{{"vectors", *vecs}}.dump(), "application/json");
    });
    http.Get("/sound/status", [&](const httplib::Request&, httplib::Response& res) {
        res.set_content(sound.status().dump(), "application/json");
    });
    http.Post("/sound/index", [&](const httplib::Request&, httplib::Response& res) {
        res.set_content(Json{{"started", startIndexing()}}.dump(), "application/json");
    });

    // Sing mode's stems.
    http.Post("/karaoke/stems", [&](const httplib::Request& req, httplib::Response& res) {
        Json body;
        try {
            body = Json::parse(req.body);
        } catch (const std::exception&) {
            res.status = 422;
            return;
        }
        int status = 200;
        const Json r = karaoke.stems(body, status);
        res.status = status;
        res.set_content(r.dump(), "application/json");
    });
    http.Get("/karaoke/status", [&](const httplib::Request&, httplib::Response& res) {
        res.set_content(karaoke.status().dump(), "application/json");
    });
    // The finished file, with byte ranges (the phone seeks in it).
    http.Get(R"(/karaoke/file/([0-9a-fA-F]{32}\.ogg))", [&](const httplib::Request& req, httplib::Response& res) {
        const std::string path = karaoke.file(req.matches[1]);
        if (path.empty()) {
            res.status = 404;
            return;
        }
        const size_t size = static_cast<size_t>(fs::file_size(path, ec));
        res.set_content_provider(size, "audio/ogg", [path](size_t offset, size_t length, httplib::DataSink& sink) {
            std::ifstream in(path, std::ios::binary);
            in.seekg(static_cast<std::streamoff>(offset));
            std::vector<char> buf(std::min<size_t>(length, 256 * 1024));
            size_t left = length;
            while (left > 0 && in) {
                in.read(buf.data(), static_cast<std::streamsize>(std::min(left, buf.size())));
                const auto got = static_cast<size_t>(in.gcount());
                if (got == 0 || !sink.write(buf.data(), got)) return false;
                left -= got;
            }
            return true;
        });
    });

    // Quiet models go: the voice and the sentence model after ten minutes, the writer after eight, the vocals model
    // after five. New songs are mapped once a night, at indexAt (local time).
    std::atomic<bool> running{true};
    std::thread janitor([&] {
        // Started after tonight's time: the first run is tomorrow (not straight away on every restart).
        std::string lastNight;
        {
            const std::time_t now = std::time(nullptr);
            std::tm tm{};
            localtime_r(&now, &tm);
            char hm[6], day[11];
            std::strftime(hm, sizeof hm, "%H:%M", &tm);
            std::strftime(day, sizeof day, "%Y-%m-%d", &tm);
            if (std::string(hm) >= cfg.indexAt) lastNight = day;
        }
        while (running) {
            for (int i = 0; i < 30 && running; i++) std::this_thread::sleep_for(std::chrono::seconds(1));
            voice.unloadIfIdle(std::chrono::minutes(10));
            writer.stopIfIdle(std::chrono::minutes(8));
            separator.unloadIfIdle(std::chrono::minutes(5));
            if (!sound.indexing()) clap.unloadIfIdle(std::chrono::minutes(10));
            if (cfg.indexAt.size() == 5) {
                const std::time_t now = std::time(nullptr);
                std::tm tm{};
                localtime_r(&now, &tm);
                char hm[6], day[11];
                std::strftime(hm, sizeof hm, "%H:%M", &tm);
                std::strftime(day, sizeof day, "%Y-%m-%d", &tm);
                if (std::string(hm) >= cfg.indexAt && lastNight != day) {
                    lastNight = day;
                    startIndexing();
                }
            }
        }
    });
    std::thread([&http, stopSignals] {
        int sig = 0;
        sigwait(&stopSignals, &sig);
        std::cerr << "Stopping\n";
        http.stop();
    }).detach();
    std::cerr << "Finstack Sidecar on http://" << cfg.host << ":" << cfg.port << " (" << threads << " threads)\n";
    const bool ok = http.listen(cfg.host, cfg.port);
    running = false;
    sound.stop();
    janitor.join();
    if (indexer.joinable()) indexer.join();
    writer.stop();
    return ok ? 0 : 1;
}

} // namespace sidecar
