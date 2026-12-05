// sidecar-check: compares the Sidecar's model front ends with the reference outputs export_models.py saved.
//   sidecar-check <models dir>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>

#include <nlohmann/json.hpp>

#include "clap.hpp"
#include "dsp.hpp"
#include "npy.hpp"
#include "media.hpp"
#include "separator.hpp"
#include "soundmap.hpp"
#include <sqlite3.h>
#include "tokenizer.hpp"

using namespace sidecar;
namespace fs = std::filesystem;

static double cosine(const std::vector<float>& a, const std::vector<float>& b) {
    double ab = 0, aa = 0, bb = 0;
    for (size_t i = 0; i < a.size() && i < b.size(); i++) ab += a[i] * b[i], aa += a[i] * a[i], bb += b[i] * b[i];
    return ab / (std::sqrt(aa * bb) + 1e-12);
}

// sidecar-check --library <models dir> <sound dir copy> <jellyfin db> <media-to>: songs recomputed from their files
// against the index the old companion made, and vectors.bin written again into the copy.
static int library(const fs::path& models, const fs::path& sound, const std::string& db, const std::string& mediaTo) {
    LibraryConfig lib{db, "/media/", mediaTo};
    Clap clap((models / "clap2").string(), 6);
    sqlite3* idx = nullptr;
    sqlite3_open_v2((sound / "index.sqlite").c_str(), &idx, SQLITE_OPEN_READONLY, nullptr);
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(idx, "SELECT id, emb FROM songs ORDER BY random() LIMIT 3", -1, &st, nullptr);
    int bad = 0;
    while (sqlite3_step(st) == SQLITE_ROW) {
        const std::string id = reinterpret_cast<const char*>(sqlite3_column_text(st, 0));
        const auto* h = static_cast<const uint16_t*>(sqlite3_column_blob(st, 1));
        std::vector<float> stored(960);
        for (size_t i = 0; i < 960; i++) stored[i] = halfToFloat(h[i]);
        double secs = 0;
        const std::string path = songFile(lib, id, &secs);
        if (secs <= 0) secs = 180;
        std::vector<float> sum(960, 0.f);
        const auto t0 = std::chrono::steady_clock::now();
        for (double spot : {0.3, 0.6}) {
            const double start = std::max(0.0, std::min(secs * spot, secs - 20));
            auto wave = media::decode(path, 32000, 1, start, 20, nullptr);
            const auto v = clap.audio(std::move(wave));
            for (size_t i = 0; i < v.size(); i++) sum[i] += v[i];
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const double c = cosine(sum, stored);
        bad += c < 0.98;
        std::printf("song %s: cosine %.4f with the old index (%.0f ms for two clips) %s\n", id.c_str(), c, ms, path.c_str());
    }
    sqlite3_finalize(st);
    sqlite3_close(idx);
    clap.unloadIfIdle(std::chrono::seconds(0));
    // vectors.bin again, into the copy, then the same as the old one?
    const fs::path old = sound / "vectors.old";
    fs::copy_file(sound / "vectors.bin", old, fs::copy_options::overwrite_existing);
    SoundMap map(sound.string(), lib, clap);
    std::string error;
    const auto t0 = std::chrono::steady_clock::now();
    if (!map.exportVectors(&error)) std::printf("export: %s\n", error.c_str()), bad++;
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::ifstream a(old, std::ios::binary), b(sound / "vectors.bin", std::ios::binary);
    const std::string x((std::istreambuf_iterator<char>(a)), {}), y((std::istreambuf_iterator<char>(b)), {});
    size_t diff = 0;
    for (size_t i = 0; i < std::min(x.size(), y.size()); i++) diff += x[i] != y[i];
    std::printf("vectors.bin in %.1f s: %zu bytes (old %zu), %zu bytes differ\n", s, y.size(), x.size(), diff);
    std::printf(bad ? "%d checks failed\n" : "all checks passed\n", bad);
    return bad ? 1 : 0;
}

int main(int argc, char** argv) {
    if (argc > 5 && std::string(argv[1]) == "--library") return library(argv[2], argv[3], argv[4], argv[5]);
    const bool onlySeparator = argc > 2 && std::string(argv[2]) == "--separator";
    const fs::path dir = argc > 1 ? argv[1] : ".";
    const fs::path c = dir / "clap2";
    int bad = 0;
    if (!onlySeparator) {
    std::ifstream in(c / "reference.json");
    const auto ref = nlohmann::json::parse(in);
    BpeTokenizer tok;
    tok.load((c / "r50k_base.tiktoken").string());
    for (size_t s = 0; s < ref["sentences"].size(); s++) {
        const auto ids = tok.encode(ref["sentences"][s].get<std::string>());
        std::vector<int64_t> want;
        for (const auto& t : ref["tokens"][s]) {
            const int64_t v = t.get<int64_t>();
            if (v != 50258 && v != 50259 && v != 50257) want.push_back(v);
        }
        const bool same = ids == want;
        bad += !same;
        std::printf("tokens %zu: %s\n", s, same ? "same" : "DIFFERENT");
        if (!same) {
            for (auto v : ids) std::printf("%lld ", static_cast<long long>(v));
            std::printf("\n");
        }
    }
    Clap clap(c.string(), 6);
    std::vector<std::string> sentences;
    for (const auto& s : ref["sentences"]) sentences.push_back(s.get<std::string>());
    const auto vecs = clap.text(sentences);
    for (size_t s = 0; s < vecs.size(); s++) {
        const double cs = cosine(vecs[s], ref["text"][s].get<std::vector<float>>());
        bad += cs < 0.999;
        std::printf("text %zu: cosine %.6f\n", s, cs);
    }
    if (vecs.empty()) std::printf("text: %s\n", clap.problem().c_str()), bad++;
    clap.unloadIfIdle(std::chrono::seconds(0));  // one model in memory at a time
    NpyArray wave, patchesRef;
    readNpy((c / "ref_wave.npy").string(), wave);
    readNpy((c / "ref_patches.npy").string(), patchesRef);
    size_t frames = 0, count = 0;
    const auto mel = dsp::logMel(wave.data, frames);
    std::vector<int64_t> coords;
    const auto p = dsp::patches(mel, frames, coords, count);
    double maxd = 0;
    for (size_t i = 0; i < p.size() && i < patchesRef.data.size(); i++) maxd = std::max(maxd, std::fabs(static_cast<double>(p[i]) - patchesRef.data[i]));
    std::printf("patches: %zu (reference %zu), largest difference %.5f dB\n", count, patchesRef.shape.empty() ? 0 : patchesRef.shape[0], maxd);
    bad += maxd > 0.05 || p.size() != patchesRef.data.size();
    const auto a = clap.audio(wave.data);
    const double ca = cosine(a, ref["audio"].get<std::vector<float>>());
    std::printf("audio: cosine %.6f %s\n", ca, a.empty() ? clap.problem().c_str() : "");
    bad += ca < 0.999;
    clap.unloadIfIdle(std::chrono::seconds(0));
    }
    // The separator on the reference chunk.
    NpyArray rin, rout;
    if (readNpy((dir / "roformer/ref_in.npy").string(), rin) && readNpy((dir / "roformer/ref_out.npy").string(), rout)) {
        Separator sep((dir / "roformer").string(), 6);
        const auto rss = [] {
            std::ifstream st("/proc/self/status");
            std::string line, cur, peak;
            while (std::getline(st, line)) {
                if (line.rfind("VmRSS:", 0) == 0) cur = line.substr(6);
                if (line.rfind("VmHWM:", 0) == 0) peak = line.substr(6);
            }
            return "now" + cur + ", peak" + peak;
        };
        std::printf("before loading: %s\n", rss().c_str());
        sep.warm();
        std::printf("loaded: %s\n", rss().c_str());
        const size_t n = rin.shape[1];
        std::vector<float> stereo(n * 2);
        for (size_t i = 0; i < n; i++) stereo[i * 2] = rin.data[i], stereo[i * 2 + 1] = rin.data[n + i];
        const auto t0 = std::chrono::steady_clock::now();
        const auto v = sep.chunk(stereo);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        std::printf("after one chunk: %s\n", rss().c_str());
        double err = 0, sig = 0;
        const size_t m = rout.shape[1];
        for (size_t ch = 0; ch < 2; ch++)
            for (size_t i = 0; i < m && i < v.size() / 2; i++) {
                const double d = v[i * 2 + ch] - rout.data[ch * m + i];
                err += d * d;
                sig += static_cast<double>(rout.data[ch * m + i]) * rout.data[ch * m + i];
            }
        const double snr = 10 * std::log10(sig / (err + 1e-20));
        std::printf("separator: one 8 s chunk in %lld ms, matches the reference to %.1f dB %s\n", static_cast<long long>(ms), snr,
                    v.empty() ? sep.problem().c_str() : "");
        bad += snr < 40;
    }
    std::printf(bad ? "%d checks failed\n" : "all checks passed\n", bad);
    return bad ? 1 : 0;
}
