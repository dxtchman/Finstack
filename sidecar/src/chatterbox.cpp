#include "chatterbox.hpp"

#include <httplib.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <thread>

#include <csignal>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include "audio.hpp"

extern char** environ;

namespace sidecar {
namespace fs = std::filesystem;
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;

namespace {

bool isClip(const fs::path& p) {
    std::string ext = p.extension().string();
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext == ".wav" || ext == ".flac" || ext == ".mp3" || ext == ".ogg" || ext == ".m4a";
}

// "Emma.wav" -> "emma", as the worker names them.
std::string voiceId(const std::string& stem) {
    std::string id;
    bool dash = false;
    for (unsigned char c : stem) {
        if (std::isalnum(c)) {
            if (dash && !id.empty()) id += '-';
            dash = false;
            id += static_cast<char>(std::tolower(c));
        } else {
            dash = true;
        }
    }
    return id;
}

long long mtimeOf(const fs::path& p) {
    std::error_code ec;
    const auto t = fs::last_write_time(p, ec);
    if (ec) return 0;
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::clock_cast<std::chrono::system_clock>(t).time_since_epoch())
        .count();
}

// A long line in pieces of at most ~320 characters, at sentence ends: Turbo drifts on longer text, and said in one go
// the sentences flow into each other as real talk does (said a sentence at a time, the joins sounded stitched).
std::vector<std::string> pieces(const std::string& text, size_t limit = 320) {
    if (text.size() <= limit) return {text};
    std::vector<std::string> sentences;
    std::string cur;
    for (size_t i = 0; i < text.size(); i++) {
        cur += text[i];
        if ((text[i] == '.' || text[i] == '!' || text[i] == '?') && (i + 1 == text.size() || text[i + 1] == ' ')) {
            sentences.push_back(cur);
            cur.clear();
            while (i + 1 < text.size() && text[i + 1] == ' ') i++;
        }
    }
    if (!cur.empty()) sentences.push_back(cur);
    std::vector<std::string> out;
    std::string piece;
    for (const auto& s : sentences) {
        if (!piece.empty() && piece.size() + 1 + s.size() > limit) {
            out.push_back(piece);
            piece.clear();
        }
        piece += piece.empty() ? s : " " + s;
    }
    if (!piece.empty()) out.push_back(piece);
    return out;
}

// The silence the model leaves at either end, cut to 30 ms.
void trim(std::vector<float>& w) {
    size_t first = 0, last = w.size();
    while (first < w.size() && std::fabs(w[first]) <= 0.01f) first++;
    while (last > first && std::fabs(w[last - 1]) <= 0.01f) last--;
    if (first >= last) return;
    const size_t pad = static_cast<size_t>(0.03 * Chatterbox::kRate);
    first = first > pad ? first - pad : 0;
    last = std::min(w.size(), last + pad);
    w = std::vector<float>(w.begin() + static_cast<std::ptrdiff_t>(first), w.begin() + static_cast<std::ptrdiff_t>(last));
}

uint64_t fnv(const std::string& s) {
    uint64_t h = 1469598103934665603ull;
    for (unsigned char c : s) h = (h ^ c) * 1099511628211ull;
    return h;
}

} // namespace

Chatterbox::Chatterbox(ChatterboxConfig cfg) : cfg_(std::move(cfg)) {}

Chatterbox::~Chatterbox() {
    close();
    std::thread old;
    {
        std::lock_guard<std::mutex> g(m_);
        old = std::move(loader_);
    }
    if (old.joinable()) old.join();
}

bool Chatterbox::configured() const {
    std::error_code ec;
    if (cfg_.python.empty() || cfg_.worker.empty() || cfg_.model.empty()) return false;
    if (access(cfg_.python.c_str(), X_OK) != 0 || !fs::exists(cfg_.worker, ec)) return false;
    if (!fs::exists(fs::path(cfg_.model) / "t3_turbo_v1.safetensors", ec) ||
        !fs::exists(fs::path(cfg_.model) / "s3gen_meanflow.safetensors", ec))
        return false;
    return true;
}

std::string Chatterbox::problem() const {
    if (!configured()) return "Chatterbox isn't set up (chatterbox-python, chatterbox-model in the settings)";
    std::lock_guard<std::mutex> g(m_);
    return problem_;
}

std::vector<ChatterboxVoice> Chatterbox::voices() const {
    std::vector<ChatterboxVoice> out;
    std::error_code ec;
    if (fs::exists(fs::path(cfg_.model) / "conds.pt", ec)) out.push_back({"default", "Chatterbox", 0});
    std::vector<fs::path> clips;
    for (const auto& e : fs::directory_iterator(cfg_.voices, ec))
        if (e.is_regular_file(ec) && isClip(e.path())) clips.push_back(e.path());
    std::sort(clips.begin(), clips.end());
    for (const auto& p : clips) {
        const std::string id = voiceId(p.stem().string());
        if (id.empty() || id == "default") continue;
        out.push_back({id, p.stem().string(), mtimeOf(p)});
    }
    return out;
}

bool Chatterbox::hasVoice(const std::string& id) const {
    for (const auto& v : voices())
        if (v.id == id) return true;
    return false;
}

void Chatterbox::warm() {
    std::thread old;
    {
        std::lock_guard<std::mutex> g(m_);
        lastUse_ = Clock::now();
        if (closed_ || !configured()) return;
        if (state_ == State::Ready && aliveLocked()) return;
        if (state_ == State::Starting) return;
        // After a failure (the card busy or full, a broken setup) the next try waits two minutes.
        if (state_ == State::Failed && Clock::now() - failedAt_ < std::chrono::minutes(2)) return;
        state_ = State::Starting;
        problem_.clear();
        old = std::move(loader_);
        loader_ = std::thread([this, gen = ++gen_] { loadThread(gen); });
    }
    if (old.joinable()) old.join();
}

bool Chatterbox::spawnLocked() {
    // A worker left behind (a crash) still holds the port and the card's memory: ask it to go first.
    {
        httplib::Client old("127.0.0.1", cfg_.port);
        old.set_connection_timeout(0, 300000);
        old.set_read_timeout(1, 0);
        if (auto r = old.Post("/quit", "{}", "application/json"); r) std::this_thread::sleep_for(std::chrono::milliseconds(800));
    }
    const fs::path dir = fs::path(cfg_.dataDir) / "chatterbox";
    std::error_code ec;
    fs::create_directories(dir / "conds", ec);
    fs::create_directories(dir / "miopen", ec);
    std::vector<std::string> args = {cfg_.python, "-I", "-u", "-W", "ignore", cfg_.worker,
                                     "--port", std::to_string(cfg_.port), "--model", cfg_.model,
                                     "--voices", cfg_.voices, "--conds", (dir / "conds").string(),
                                     "--parent", std::to_string(getpid())};
    std::map<std::string, std::string> env;
    for (char** e = environ; e && *e; e++) {
        const std::string kv = *e;
        const auto eq = kv.find('=');
        if (eq != std::string::npos) env[kv.substr(0, eq)] = kv.substr(eq + 1);
    }
    // Only the files on disk: nothing is fetched. The card's math library keeps what it tunes between runs.
    env["HF_HUB_OFFLINE"] = "1";
    env["TRANSFORMERS_OFFLINE"] = "1";
    env["TQDM_DISABLE"] = "1";
    env["MIOPEN_FIND_MODE"] = "FAST";
    env["MIOPEN_USER_DB_PATH"] = (dir / "miopen").string();
    env["MIOPEN_CUSTOM_CACHE_DIR"] = (dir / "miopen").string();
    env["MIOPEN_LOG_LEVEL"] = "3";
    env["OMP_NUM_THREADS"] = std::to_string(std::max(1, cfg_.threads));
    for (const auto& [k, v] : cfg_.env) env[k] = v;
    std::vector<std::string> envStrings;
    for (const auto& [k, v] : env) envStrings.push_back(k + "=" + v);
    std::vector<char*> argv, envp;
    for (auto& a : args) argv.push_back(a.data());
    argv.push_back(nullptr);
    for (auto& e : envStrings) envp.push_back(e.data());
    envp.push_back(nullptr);
    const pid_t pid = fork();
    if (pid < 0) {
        problem_ = "couldn't start the Chatterbox worker";
        return false;
    }
    if (pid == 0) {
        // Only what's safe between fork and exec: a little below the Sidecar's priority, and its chatter (the model's
        // progress prints) out of the log; its own lines go to stderr. (It watches for the Sidecar going itself,
        // --parent: the kernel's parent-death signal follows the thread that started it, which ends after loading.)
        setpriority(PRIO_PROCESS, 0, getpriority(PRIO_PROCESS, 0) + 2);
        const int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, 0);
            dup2(devnull, 1);
        }
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, nullptr);
        execve(argv[0], argv.data(), envp.data());
        _exit(127);
    }
    pid_ = pid;
    return true;
}

void Chatterbox::loadThread(uint64_t gen) {
    const auto t0 = Clock::now();
    {
        std::lock_guard<std::mutex> g(m_);
        if (gen != gen_) return;
        if (!spawnLocked()) {
            state_ = State::Failed;
            failedAt_ = Clock::now();
            changed_.notify_all();
            return;
        }
    }
    httplib::Client client("127.0.0.1", cfg_.port);
    client.set_connection_timeout(0, 500000);
    bool up = false;
    for (int i = 0; i < 240 && !up; i++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        {
            std::lock_guard<std::mutex> g(m_);
            if (gen != gen_ || !aliveLocked()) break;
        }
        if (auto r = client.Get("/health"); r && r->status == 200) up = true;
    }
    std::string why = "the Chatterbox worker didn't start";
    Json took;
    if (up) {
        client.set_read_timeout(300, 0);
        if (auto r = client.Post("/load", "{}", "application/json"); r && r->status == 200) {
            try {
                took = Json::parse(r->body).value("took", Json::object());
            } catch (const std::exception&) {
            }
            std::lock_guard<std::mutex> g(m_);
            if (gen != gen_) return;
            state_ = State::Ready;
            lastUse_ = Clock::now();
            changed_.notify_all();
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();
            std::cerr << "chatterbox: ready in " << ms << " ms " << took.dump() << "\n";
            return;
        } else if (r) {
            try {
                why = "Chatterbox couldn't load: " + Json::parse(r->body).value("detail", r->body);
            } catch (const std::exception&) {
                why = "Chatterbox couldn't load (HTTP " + std::to_string(r->status) + ")";
            }
        } else {
            why = "the Chatterbox worker stopped while loading";
        }
    }
    std::lock_guard<std::mutex> g(m_);
    if (gen != gen_) return;
    std::cerr << "chatterbox: " << why << "\n";
    killLocked();
    problem_ = why;
    state_ = State::Failed;
    failedAt_ = Clock::now();
    changed_.notify_all();
}

bool Chatterbox::aliveLocked() {
    if (pid_ <= 0) return false;
    int status = 0;
    if (waitpid(pid_, &status, WNOHANG) == pid_) {
        pid_ = 0;
        if (state_ == State::Ready) state_ = State::Stopped;
        return false;
    }
    return true;
}

void Chatterbox::killLocked() {
    if (pid_ > 0) {
        {
            httplib::Client c("127.0.0.1", cfg_.port);
            c.set_connection_timeout(0, 300000);
            c.set_read_timeout(1, 0);
            c.Post("/quit", "{}", "application/json");
        }
        bool gone = false;
        for (int i = 0; i < 30 && !gone; i++) {
            int status = 0;
            if (waitpid(pid_, &status, WNOHANG) == pid_) gone = true;
            else std::this_thread::sleep_for(std::chrono::milliseconds(100));
            if (i == 15 && !gone) kill(pid_, SIGTERM);
        }
        if (!gone) {
            kill(pid_, SIGKILL);
            waitpid(pid_, nullptr, 0);
        }
        pid_ = 0;
    }
    if (state_ != State::Failed) state_ = State::Stopped;
    changed_.notify_all();
}

void Chatterbox::stopIfIdle(std::chrono::seconds idleFor) {
    std::unique_lock<std::mutex> talking(talk_, std::try_to_lock);
    if (!talking.owns_lock()) return;
    std::lock_guard<std::mutex> g(m_);
    if (state_ == State::Starting || pid_ <= 0) return;
    if (Clock::now() - lastUse_ < idleFor) return;
    std::cerr << "chatterbox: stopped (quiet for " << idleFor.count() / 60 << " minutes)\n";
    gen_++;
    killLocked();
}

void Chatterbox::stop() {
    std::lock_guard<std::mutex> g(m_);
    gen_++;
    killLocked();
}

void Chatterbox::close() {
    closed_ = true;
    stop();
}

std::vector<float> Chatterbox::sayPiece(const std::string& text, const std::string& voice, const Delivery& d,
                                        uint64_t seed) {
    httplib::Client client("127.0.0.1", cfg_.port);
    client.set_connection_timeout(1, 0);
    client.set_read_timeout(120, 0);
    const Json body{{"text", text},           {"voice", voice},       {"temperature", d.temperature},
                    {"top_p", d.topP},        {"repetition_penalty", d.repetition}, {"pace", d.pace},
                    {"seed", static_cast<long long>(seed & 0x7FFFFFFF)}};
    auto r = client.Post("/speak", body.dump(), "application/json");
    if (r && r->status == 200) {
        std::vector<float> w(r->body.size() / sizeof(float));
        std::memcpy(w.data(), r->body.data(), w.size() * sizeof(float));
        return w;
    }
    std::lock_guard<std::mutex> g(m_);
    if (!r) {
        // The worker went (out of the card's memory, killed): the next line starts it again.
        problem_ = "the Chatterbox worker stopped";
        gen_++;
        killLocked();
        state_ = State::Failed;
        failedAt_ = Clock::now();
    } else {
        try {
            problem_ = "Chatterbox: " + Json::parse(r->body).value("detail", r->body);
        } catch (const std::exception&) {
            problem_ = "Chatterbox answered HTTP " + std::to_string(r->status);
        }
    }
    return {};
}

std::vector<float> Chatterbox::say(const std::string& text, const std::string& voice, const Delivery& d,
                                   std::chrono::seconds wait, bool background) {
    if (!configured()) return {};
    struct Waiting {
        std::atomic<int>& n;
        bool on;
        Waiting(std::atomic<int>& n, bool on) : n(n), on(on) {
            if (on) n++;
        }
        ~Waiting() {
            if (on) n--;
        }
    } waiting(waiting_, !background);
    warm();
    {
        std::unique_lock<std::mutex> g(m_);
        changed_.wait_for(g, wait, [&] { return state_ != State::Starting; });
        if (state_ != State::Ready || !aliveLocked()) {
            if (state_ == State::Starting) problem_ = "Chatterbox is still loading";
            return {};
        }
    }
    // The pre-made previews wait while a DJ line wants the card.
    if (background)
        while (waiting_ > 0) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    std::lock_guard<std::mutex> talking(talk_);
    std::vector<std::vector<float>> parts;
    const auto all = pieces(text);
    for (size_t i = 0; i < all.size(); i++) {
        const std::string piece = i == 0 && !d.tag.empty() ? d.tag + " " + all[i] : all[i];
        auto w = sayPiece(piece, voice, d, fnv(voice + "|" + piece));
        if (w.empty()) return {};
        trim(w);
        parts.push_back(std::move(w));
    }
    {
        std::lock_guard<std::mutex> g(m_);
        lastUse_ = Clock::now();
    }
    return audio::join(parts, kRate);
}

} // namespace sidecar
