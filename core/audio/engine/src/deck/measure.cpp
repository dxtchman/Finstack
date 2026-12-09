// A song's tempo and beat grid, measured from the song in memory when the analyzer hasn't measured it: two 40 s
// windows (about 25% and 62% in). Translated from Sonicwave's AnalysisCore.kt (version 2), which the PC analyzer
// also uses, so a deck's grid lands where the analyzer's would.
#include <algorithm>
#include <cmath>

#include "sonica/deck.hpp"

namespace sonica::deck {

namespace {

/** Loudness envelope of a 40 s window, about 200 values per second, and where it starts in the song. */
struct Window {
    std::vector<float> env;
    double startMs = 0;
    double sumSq = 0;
    int64_t total = 0;
    double stepMs = 0;
};

std::optional<Window> window(const Track& t, int64_t startMs) {
    const int rate = t.rate();
    const int loaded = t.loaded();
    const int frame = std::max(rate / 200, 1);
    int at = static_cast<int>(std::min<int64_t>(startMs * rate / 1000, loaded));
    const int end = std::min(loaded, at + 40 * rate);
    Window w;
    w.startMs = static_cast<double>(at) * 1000.0 / rate;
    w.stepMs = frame * 1000.0 / rate;
    w.env.reserve(9000);
    double acc = 0;
    int n = 0;
    for (int i = at; i < end && w.env.size() < 9000; i++) {
        // As the analyzer reads it: 16-bit samples, the channels averaged.
        const float x = (t.sample(i, 0) + t.sample(i, 1)) / 2.f;
        const double sq = static_cast<double>(x) * x;
        acc += sq;
        w.sumSq += sq;
        w.total++;
        if (++n >= frame) {
            w.env.push_back(static_cast<float>(std::sqrt(acc / n)));
            acc = 0;
            n = 0;
        }
    }
    if (w.env.size() < 2000 || w.total == 0) return std::nullopt;
    return w;
}

/** Beat length and the position of one beat, both in envelope steps (fractional), and onset strength 0..1. */
struct Beats {
    double lag = 0, offset = 0;
    float onset = 0;
};

Beats beats(const Window& w) {
    const int n = static_cast<int>(w.env.size());
    std::vector<float> o(static_cast<size_t>(n), 0.f);
    float mean = 0;
    for (int i = 1; i < n; i++) {
        const float d = std::log(1.f + 60.f * w.env[i]) - std::log(1.f + 60.f * w.env[i - 1]);
        o[i] = d > 0.f ? d : 0.f;
        mean += o[i];
    }
    mean /= static_cast<float>(n);
    const float onset = std::clamp(mean / 0.02f, 0.f, 1.f);
    for (int i = 0; i < n; i++) o[i] -= mean;

    // Tempo: the lag where the onset curve best matches itself, leaning towards ~120 BPM.
    const int minLag = 67, maxLag = 200;
    int bestLag = 100;
    double best = 0;
    for (int lag = minLag; lag <= maxLag; lag++) {
        double s = 0;
        const int lim = n - lag;
        for (int i = 0; i < lim; i++) s += static_cast<double>(o[i]) * o[i + lag];
        const double bpm = 60000.0 / (lag * w.stepMs);
        const double z = std::log(bpm / 120.0) / std::log(2.0) / 0.7;
        const double score = s / lim * std::exp(-0.5 * z * z);
        if (score > best) {
            best = score;
            bestLag = lag;
        }
    }
    // A beat is rarely a whole number of steps: try beat lengths in 0.02-step increments around the peak, with every
    // starting offset, and keep the pair whose evenly spaced beats land on the most onsets.
    double lag = bestLag;
    int bestOff = 0;
    double bestSum = -1e9;
    for (double cand = bestLag - 0.6; cand <= bestLag + 0.6 + 1e-9; cand += 0.02) {
        for (int off = 0; off < bestLag; off++) {
            double s = 0;
            for (int k = 0;; k++) {
                const int i = static_cast<int>(std::lround(off + k * cand));
                if (i >= n) break;
                s += o[i];
                if (i > 0) s += 0.5 * o[i - 1];
                if (i + 1 < n) s += 0.5 * o[i + 1];
            }
            if (s > bestSum) {
                bestSum = s;
                bestOff = off;
                lag = cand;
            }
        }
    }
    return Beats{lag, static_cast<double>(bestOff), onset};
}

} // namespace

std::optional<Measured> measure(const Track& t) {
    const int64_t durationMs = static_cast<int64_t>(t.loaded()) * 1000 / t.rate();
    const bool longEnough = durationMs > 150000;
    const auto wa = window(t, durationMs > 100000 ? durationMs / 4 : 0);
    if (!wa) return std::nullopt;
    const Beats a = beats(*wa);
    const double rmsDb = 10.0 * std::log10(wa->sumSq / static_cast<double>(wa->total) + 1e-12);
    const double loud = std::clamp((rmsDb + 28.0) / 20.0, 0.0, 1.0);
    const float energy = static_cast<float>(0.65 * loud + 0.35 * a.onset);
    const double periodA = a.lag * wa->stepMs;
    const double phaseA = wa->startMs + a.offset * wa->stepMs;
    double period = periodA;
    if (longEnough) {
        if (const auto wb = window(t, durationMs * 62 / 100)) {
            const Beats b = beats(*wb);
            const double periodB = b.lag * wb->stepMs;
            if (std::fabs(periodB - periodA) <= 2 * wa->stepMs) {
                const double coarse = (periodA + periodB) / 2;
                const double phaseB = wb->startMs + b.offset * wb->stepMs;
                const long between = std::lround((phaseB - phaseA) / coarse);
                if (between > 20) {
                    const double exact = (phaseB - phaseA) / static_cast<double>(between);
                    if (std::fabs(exact - coarse) / coarse < 0.03) period = exact;
                }
            }
        }
    }
    if (period <= 0) return std::nullopt;
    return Measured{period, phaseA, energy};
}

} // namespace sonica::deck
