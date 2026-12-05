#include "soundmap.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <unordered_map>
#include <unordered_set>

#include <sqlite3.h>

#include "media.hpp"
#include "npy.hpp"

namespace sidecar {
namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {
constexpr size_t kDim = 960, kOut = 256;

// The tags the phone's mood and genre chips use, in the file's order, with the sentences CLAP2 hears them as.
const std::vector<std::pair<const char*, const char*>> kTags = {
    {"chill", "A calm, relaxed and mellow song."}, {"sad", "A sad, melancholic song with emotional vocals."},
    {"happy", "A happy, upbeat and cheerful song."}, {"energetic", "An energetic, intense and powerful song."},
    {"aggressive", "An aggressive song with heavy distorted guitars and screaming vocals."},
    {"party", "Energetic dance music for a party with a driving beat."}, {"romantic", "A romantic, tender love song."},
    {"dark", "A dark, moody and haunting song."}, {"dreamy", "A dreamy, atmospheric and spacey song."},
    {"focus", "Calm instrumental music for focusing and studying."},
    {"sleep", "Very quiet, slow, soothing ambient music for sleeping."}, {"workout", "Fast, high-energy music for working out."},
    {"acoustic", "A soft acoustic song with guitar and gentle singing."}, {"instrumental", "Instrumental music with no vocals."},
    {"rap", "A hip hop song with rap vocals over beats."}, {"edm", "Electronic dance music with synthesizers and a big drop."},
    {"rock", "A rock song with electric guitars, bass and drums."}, {"metal", "A heavy metal song with fast, loud distorted guitars."},
    {"pop", "A catchy pop song with a big chorus."}, {"jazz", "A jazz song with saxophone, piano and swing."},
    {"classical", "Classical orchestral music."}, {"country", "A country song with twangy guitar and a southern voice."},
    {"rnb", "A smooth R&B song with soulful vocals."}, {"lofi", "A lo-fi hip hop beat, relaxed and dusty."},
    {"dubstep", "Dubstep with heavy wobbly bass drops."}, {"house", "A four-on-the-floor house music track."},
    {"trance", "Uplifting trance music with euphoric synthesizers."}, {"dnb", "Fast drum and bass with breakbeats."},
    {"punk", "A fast, loud punk rock song."}, {"emo", "An emotional emo rock song with raw vocals."},
    {"live", "A live concert recording with a cheering crowd."}, {"female", "A song sung by a female vocalist."},
    {"male", "A song sung by a male vocalist."}, {"slow", "A slow song with a relaxed tempo."}, {"fast", "A fast song with a quick tempo."},
};

struct Db {
    sqlite3* db = nullptr;
    ~Db() { if (db) sqlite3_close(db); }
    bool open(const std::string& path, bool readOnly) {
        const std::string uri = "file:" + path + (readOnly ? "?mode=ro" : "");
        const int flags = (readOnly ? SQLITE_OPEN_READONLY : SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE) | SQLITE_OPEN_URI;
        if (sqlite3_open_v2(uri.c_str(), &db, flags, nullptr) != SQLITE_OK) return false;
        sqlite3_busy_timeout(db, 5000);
        return true;
    }
    bool exec(const char* sql) { return sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK; }
};

std::string colText(sqlite3_stmt* st, int col) {
    const auto* p = sqlite3_column_text(st, col);
    return p ? reinterpret_cast<const char*>(p) : "";
}

std::string mapPath(const LibraryConfig& lib, std::string p) {
    if (!lib.mediaTo.empty() && p.rfind(lib.mediaFrom, 0) == 0) p = lib.mediaTo + p.substr(lib.mediaFrom.size());
    return p;
}

void normalize(float* v, size_t n) {
    double s = 0;
    for (size_t i = 0; i < n; i++) s += static_cast<double>(v[i]) * v[i];
    const float k = static_cast<float>(1.0 / (std::sqrt(s) + 1e-9));
    for (size_t i = 0; i < n; i++) v[i] *= k;
}

// The top `keep` eigenvectors of a symmetric n × n matrix (cyclic Jacobi), as columns of an n × keep matrix: the
// uncentred SVD's right singular vectors when the matrix is AᵀA.
std::vector<float> topEigenvectors(std::vector<double> a, size_t n, size_t keep) {
    std::vector<double> v(n * n, 0.0);
    for (size_t i = 0; i < n; i++) v[i * n + i] = 1.0;
    for (int sweep = 0; sweep < 30; sweep++) {
        double off = 0;
        for (size_t p = 0; p < n; p++)
            for (size_t q = p + 1; q < n; q++) off += a[p * n + q] * a[p * n + q];
        if (off < 1e-18) break;
        for (size_t p = 0; p < n; p++)
            for (size_t q = p + 1; q < n; q++) {
                const double apq = a[p * n + q];
                if (std::fabs(apq) < 1e-15) continue;
                const double theta = (a[q * n + q] - a[p * n + p]) / (2 * apq);
                const double t = (theta >= 0 ? 1.0 : -1.0) / (std::fabs(theta) + std::sqrt(theta * theta + 1));
                const double c = 1 / std::sqrt(t * t + 1), s = t * c;
                for (size_t k = 0; k < n; k++) {
                    const double akp = a[k * n + p], akq = a[k * n + q];
                    a[k * n + p] = c * akp - s * akq;
                    a[k * n + q] = s * akp + c * akq;
                }
                for (size_t k = 0; k < n; k++) {
                    const double apk = a[p * n + k], aqk = a[q * n + k];
                    a[p * n + k] = c * apk - s * aqk;
                    a[q * n + k] = s * apk + c * aqk;
                }
                for (size_t k = 0; k < n; k++) {
                    const double vkp = v[k * n + p], vkq = v[k * n + q];
                    v[k * n + p] = c * vkp - s * vkq;
                    v[k * n + q] = s * vkp + c * vkq;
                }
            }
    }
    std::vector<size_t> order(n);
    for (size_t i = 0; i < n; i++) order[i] = i;
    std::sort(order.begin(), order.end(), [&](size_t x, size_t y) { return a[x * n + x] > a[y * n + y]; });
    std::vector<float> out(n * keep);
    for (size_t j = 0; j < keep && j < n; j++)
        for (size_t i = 0; i < n; i++) out[i * keep + j] = static_cast<float>(v[i * n + order[j]]);
    return out;
}

bool writeNpy(const std::string& path, const std::vector<float>& data, size_t rows, size_t cols) {
    std::string header = "{'descr': '<f4', 'fortran_order': False, 'shape': (" + std::to_string(rows) + ", " + std::to_string(cols) + "), }";
    while ((10 + header.size() + 1) % 64) header += ' ';
    header += '\n';
    std::ofstream out(path, std::ios::binary);
    out.write("\x93NUMPY\x01\x00", 8);
    const uint16_t len = static_cast<uint16_t>(header.size());
    out.write(reinterpret_cast<const char*>(&len), 2);
    out.write(header.data(), static_cast<std::streamsize>(header.size()));
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size() * 4));
    return static_cast<bool>(out);
}

} // namespace

std::vector<LibrarySong> librarySongs(const LibraryConfig& lib, std::string* error) {
    Db db;
    std::vector<LibrarySong> out;
    if (lib.jellyfinDb.empty() || !db.open(lib.jellyfinDb, true)) {
        if (error) *error = "can't read Jellyfin's database at " + lib.jellyfinDb;
        return out;
    }
    sqlite3_stmt* st = nullptr;
    const char* sql = "SELECT lower(replace(Id,'-','')), COALESCE(DateModified,''), Path, COALESCE(RunTimeTicks,0)/10000000.0 "
                      "FROM BaseItems WHERE Type='MediaBrowser.Controller.Entities.Audio.Audio' AND Path LIKE ?";
    if (sqlite3_prepare_v2(db.db, sql, -1, &st, nullptr) != SQLITE_OK) {
        if (error) *error = sqlite3_errmsg(db.db);
        return out;
    }
    const std::string like = lib.mediaFrom + "%";
    sqlite3_bind_text(st, 1, like.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW)
        out.push_back(LibrarySong{colText(st, 0), colText(st, 1), mapPath(lib, colText(st, 2)), sqlite3_column_double(st, 3)});
    sqlite3_finalize(st);
    return out;
}

std::string songFile(const LibraryConfig& lib, const std::string& id, double* seconds) {
    if (id.size() != 32) return {};
    // Jellyfin keeps ids as dashed upper-case GUIDs.
    std::string guid;
    for (size_t i = 0; i < 32; i++) {
        if (i == 8 || i == 12 || i == 16 || i == 20) guid += '-';
        guid += static_cast<char>(std::toupper(static_cast<unsigned char>(id[i])));
    }
    Db db;
    if (lib.jellyfinDb.empty() || !db.open(lib.jellyfinDb, true)) return {};
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db.db, "SELECT Path, COALESCE(RunTimeTicks,0)/10000000.0 FROM BaseItems WHERE Id = ?", -1, &st, nullptr) != SQLITE_OK)
        return {};
    sqlite3_bind_text(st, 1, guid.c_str(), -1, SQLITE_TRANSIENT);
    std::string path;
    if (sqlite3_step(st) == SQLITE_ROW) {
        path = mapPath(lib, colText(st, 0));
        if (seconds) *seconds = sqlite3_column_double(st, 1);
    }
    sqlite3_finalize(st);
    return path;
}

SoundMap::SoundMap(std::string dir, LibraryConfig lib, Clap& clap) : dir_(std::move(dir)), lib_(std::move(lib)), clap_(clap) {
    std::error_code ec;
    fs::create_directories(dir_, ec);
}

std::string SoundMap::vectorsPath() const { return (fs::path(dir_) / "vectors.bin").string(); }
bool SoundMap::hasProjection() const { return fs::exists(fs::path(dir_) / "projection.npy"); }

bool SoundMap::loadProjection() {
    if (proj_.size() == kDim * kOut) return true;
    NpyArray p;
    if (!readNpy((fs::path(dir_) / "projection.npy").string(), p) || p.data.size() != kDim * kOut) return false;
    proj_ = std::move(p.data);
    return true;
}

std::optional<std::vector<std::vector<float>>> SoundMap::text(std::vector<std::string> sentences, std::string* problem) {
    {
        std::lock_guard<std::mutex> g(m_);
        if (!loadProjection()) {
            if (problem) *problem = "the sound map isn't made yet";
            return std::nullopt;
        }
    }
    std::vector<std::string> kept;
    for (auto& s : sentences) {
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(0, 1);
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
        if (s.size() > 300) s.resize(300);
        if (!s.empty() && kept.size() < 16) kept.push_back(s);
    }
    if (kept.empty()) return std::vector<std::vector<float>>{};
    const auto vecs = clap_.text(kept);
    if (vecs.empty()) {
        if (problem) *problem = clap_.problem();
        return std::nullopt;
    }
    std::vector<std::vector<float>> out;
    for (const auto& v : vecs) {
        std::vector<float> x(kOut, 0.f);
        for (size_t i = 0; i < kDim && i < v.size(); i++)
            for (size_t j = 0; j < kOut; j++) x[j] += v[i] * proj_[i * kOut + j];
        normalize(x.data(), kOut);
        for (auto& f : x) f = std::round(f * 1e5f) / 1e5f;
        out.push_back(std::move(x));
    }
    return out;
}

Json SoundMap::status() const {
    int songs = 0;
    Db db;
    if (db.open((fs::path(dir_) / "index.sqlite").string(), true)) {
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(db.db, "SELECT count(*) FROM songs", -1, &st, nullptr) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW)
            songs = sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
    }
    std::error_code ec;
    const fs::path v = vectorsPath();
    const bool file = fs::exists(v, ec);
    long long updated = 0;
    if (file)
        updated = std::chrono::duration_cast<std::chrono::seconds>(
                      std::chrono::clock_cast<std::chrono::system_clock>(fs::last_write_time(v, ec)).time_since_epoch())
                      .count();
    return Json{{"songs", songs}, {"file", file}, {"updated", updated}, {"indexing", busy_.load()},
                {"done", done_.load()}, {"todo", todo_.load()}};
}

void SoundMap::index(int limit) {
    if (busy_.exchange(true)) return;
    stop_ = false;
    done_ = 0;
    struct Reset {
        std::atomic<bool>& b;
        ~Reset() { b = false; }
    } reset{busy_};
    std::string error;
    const auto songs = librarySongs(lib_, &error);
    if (songs.empty()) {
        std::cerr << "sound map: " << (error.empty() ? "no songs in Jellyfin" : error) << "\n";
        return;
    }
    Db db;
    if (!db.open((fs::path(dir_) / "index.sqlite").string(), false)) return;
    db.exec("CREATE TABLE IF NOT EXISTS songs (id TEXT PRIMARY KEY, modified TEXT, emb BLOB)");
    std::unordered_map<std::string, std::string> have;
    {
        sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db.db, "SELECT id, modified FROM songs", -1, &st, nullptr);
        while (sqlite3_step(st) == SQLITE_ROW) have[colText(st, 0)] = colText(st, 1);
        sqlite3_finalize(st);
    }
    std::vector<const LibrarySong*> todo;
    std::error_code ec;
    for (const auto& s : songs) {
        const auto it = have.find(s.id);
        if ((it == have.end() || it->second != s.modified) && fs::exists(s.path, ec)) todo.push_back(&s);
        if (limit > 0 && static_cast<int>(todo.size()) >= limit) break;
    }
    todo_ = static_cast<int>(todo.size());
    std::cerr << "sound map: " << have.size() << " songs mapped, " << todo.size() << " to do\n";
    sqlite3_stmt* put = nullptr;
    sqlite3_prepare_v2(db.db, "INSERT OR REPLACE INTO songs VALUES (?,?,?)", -1, &put, nullptr);
    const auto t0 = std::chrono::steady_clock::now();
    db.exec("BEGIN");
    for (const auto* s : todo) {
        if (stop_) break;
        const double secs = s->seconds > 0 ? s->seconds : 180;
        std::vector<float> sum(kDim, 0.f);
        int clips = 0;
        for (const double spot : {0.3, 0.6}) {
            const double start = std::max(0.0, std::min(secs * spot, secs - Clap::kClipSeconds));
            auto wave = media::decode(s->path, Clap::kRate, 1, start, Clap::kClipSeconds, nullptr);
            if (wave.size() < static_cast<size_t>(Clap::kRate) * 3) continue;
            const auto v = clap_.audio(std::move(wave));
            if (v.size() != kDim) continue;
            for (size_t i = 0; i < kDim; i++) sum[i] += v[i];
            clips++;
        }
        done_++;
        if (!clips) continue;
        normalize(sum.data(), kDim);
        std::vector<uint16_t> half(kDim);
        for (size_t i = 0; i < kDim; i++) half[i] = floatToHalf(sum[i]);
        sqlite3_bind_text(put, 1, s->id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(put, 2, s->modified.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_blob(put, 3, half.data(), static_cast<int>(half.size() * 2), SQLITE_TRANSIENT);
        sqlite3_step(put);
        sqlite3_reset(put);
        if (done_ % 20 == 0) {
            db.exec("COMMIT");
            db.exec("BEGIN");
            const double rate = done_ / std::max(1.0, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
            std::cerr << "sound map: " << done_ << "/" << todo.size() << " (" << rate * 60 << " songs a minute)\n";
        }
    }
    db.exec("COMMIT");
    sqlite3_finalize(put);
    std::cerr << "sound map: mapped " << done_ << " songs\n";
    if (done_ > 0 || !fs::exists(vectorsPath())) {
        std::string e;
        if (!exportVectors(&e)) std::cerr << "sound map: " << e << "\n";
    }
}

bool SoundMap::exportVectors(std::string* error) {
    std::string e;
    const auto songs = librarySongs(lib_, &e);
    std::unordered_set<std::string> alive;
    for (const auto& s : songs) alive.insert(s.id);
    Db db;
    if (!db.open((fs::path(dir_) / "index.sqlite").string(), true)) {
        if (error) *error = "no index yet";
        return false;
    }
    std::vector<std::pair<std::string, std::vector<float>>> rows;
    {
        sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db.db, "SELECT id, emb FROM songs", -1, &st, nullptr);
        while (sqlite3_step(st) == SQLITE_ROW) {
            const std::string id = colText(st, 0);
            if (!alive.count(id) || sqlite3_column_bytes(st, 1) != static_cast<int>(kDim * 2)) continue;
            const auto* h = static_cast<const uint16_t*>(sqlite3_column_blob(st, 1));
            std::vector<float> v(kDim);
            for (size_t i = 0; i < kDim; i++) v[i] = halfToFloat(h[i]);
            rows.emplace_back(id, std::move(v));
        }
        sqlite3_finalize(st);
    }
    if (rows.size() < 10) {
        if (error) *error = "too few songs to export";
        return false;
    }
    std::lock_guard<std::mutex> g(m_);
    if (!loadProjection()) {
        // A fresh install: the uncentred SVD's top 256 directions, from AᵀA.
        std::vector<double> ata(kDim * kDim, 0.0);
        for (const auto& [id, v] : rows)
            for (size_t i = 0; i < kDim; i++)
                for (size_t j = i; j < kDim; j++) ata[i * kDim + j] += static_cast<double>(v[i]) * v[j];
        for (size_t i = 0; i < kDim; i++)
            for (size_t j = 0; j < i; j++) ata[i * kDim + j] = ata[j * kDim + i];
        proj_ = topEigenvectors(std::move(ata), kDim, kOut);
        writeNpy((fs::path(dir_) / "projection.npy").string(), proj_, kDim, kOut);
    }
    // The tags: CLAP2's sentences for them (tags.npy), made now if missing.
    NpyArray tags;
    if (!readNpy((fs::path(dir_) / "tags.npy").string(), tags) || tags.data.size() != kTags.size() * kDim) {
        std::vector<std::string> s;
        for (const auto& t : kTags) s.push_back(t.second);
        const auto v = clap_.text(s);
        tags.data.clear();
        for (const auto& x : v) tags.data.insert(tags.data.end(), x.begin(), x.end());
        if (tags.data.size() == kTags.size() * kDim) writeNpy((fs::path(dir_) / "tags.npy").string(), tags.data, kTags.size(), kDim);
    }
    const bool haveTags = tags.data.size() == kTags.size() * kDim;
    const auto project = [&](const float* a, float* x) {
        std::fill(x, x + kOut, 0.f);
        for (size_t i = 0; i < kDim; i++) {
            const float ai = a[i];
            const float* row = proj_.data() + i * kOut;
            for (size_t j = 0; j < kOut; j++) x[j] += ai * row[j];
        }
        normalize(x, kOut);
    };
    const fs::path tmp = fs::path(dir_) / "vectors.tmp";
    std::ofstream out(tmp, std::ios::binary);
    const auto i32 = [&](int32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
    out.write("JWS1", 4);
    i32(1);
    i32(static_cast<int32_t>(rows.size()));
    i32(static_cast<int32_t>(kOut));
    i32(haveTags ? static_cast<int32_t>(kTags.size()) : 0);
    std::vector<float> x(kOut);
    if (haveTags)
        for (size_t t = 0; t < kTags.size(); t++) {
            const int16_t len = static_cast<int16_t>(std::strlen(kTags[t].first));
            out.write(reinterpret_cast<const char*>(&len), 2);
            out.write(kTags[t].first, len);
            project(tags.data.data() + t * kDim, x.data());
            out.write(reinterpret_cast<const char*>(x.data()), static_cast<std::streamsize>(kOut * 4));
        }
    std::vector<int8_t> q(kOut);
    for (const auto& [id, v] : rows) {
        project(v.data(), x.data());
        float mx = 0;
        for (float f : x) mx = std::max(mx, std::fabs(f));
        float scale = mx / 127.0f;
        if (scale == 0) scale = 1e-9f;
        for (size_t j = 0; j < kOut; j++) q[j] = static_cast<int8_t>(std::clamp(std::round(x[j] / scale), -127.0f, 127.0f));
        unsigned char idb[16];
        for (size_t k = 0; k < 16; k++) idb[k] = static_cast<unsigned char>(std::stoi(id.substr(k * 2, 2), nullptr, 16));
        out.write(reinterpret_cast<const char*>(idb), 16);
        out.write(reinterpret_cast<const char*>(&scale), 4);
        out.write(reinterpret_cast<const char*>(q.data()), static_cast<std::streamsize>(kOut));
    }
    out.close();
    if (!out) {
        if (error) *error = "couldn't write vectors.bin";
        return false;
    }
    std::error_code ec;
    fs::rename(tmp, vectorsPath(), ec);
    std::cerr << "sound map: exported " << rows.size() << " songs\n";
    return !ec;
}

} // namespace sidecar
