// Translated from shared/common/com/andy/jellywave/AutomixCore.kt. Kotlin's Float and Double rules are kept: a
// Float times a Double is a Double, Float.toLong() truncates towards zero.
#include "sonica/automix.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

#include "sonica/kt.hpp"

namespace sonica::automix {

namespace {

constexpr double kPi = 3.14159265358979323846;

/** Kotlin's Float.toLong(): towards zero, NaN is 0, out of range saturates. */
int64_t toLong(float v) {
    if (std::isnan(v)) return 0;
    if (v >= 9.2233720368547758e18f) return std::numeric_limits<int64_t>::max();
    if (v <= -9.2233720368547758e18f) return std::numeric_limits<int64_t>::min();
    return static_cast<int64_t>(v);
}

} // namespace

const std::vector<Style>& styles() {
    static const std::vector<Style> list = {
        {"blend", "Smooth blend", "Both songs crossfade smoothly."},
        {"bassswap", "Bass swap",
         "The next song comes in without its bass, then the basses swap on the beat, like a club DJ."},
        {"filter", "Filter sweep", "The old song thins out as a filter sweeps up through it."},
        {"echo", "Echo out", "The old song stops on an echo that fades away under the new one."},
        {"mix", "Mix it up (best for each change)",
         "Picks the best style for each change: a bass swap between two energetic songs whose beats line up, a "
         "filter sweep into a calmer song, an echo out when the beats don't line up, a smooth blend for quiet "
         "songs."},
    };
    return list;
}

std::string styleName(const std::string& id) {
    for (const auto& s : styles())
        if (id == s.id) return s.name;
    return "Smooth blend";
}

std::string styleHelp(const std::string& id) {
    for (const auto& s : styles())
        if (id == s.id) return s.help;
    return {};
}

std::string bestStyle(std::optional<float> from, std::optional<float> to, bool beatMatched) {
    const float a = from && *from >= 0.f ? *from : 0.5f;
    const float b = to && *to >= 0.f ? *to : 0.5f;
    if (a < 0.35f && b < 0.35f) return "blend";
    if (!beatMatched) return a >= 0.5f ? "echo" : "blend";
    if (a - b > 0.25f) return "filter";
    if (b - a > 0.2f) return "bassswap";
    if ((a + b) / 2 >= 0.5f) return "bassswap";
    return "blend";
}

std::string StylePicker::pick(const std::string& chosen, std::optional<float> fromEnergy,
                              std::optional<float> toEnergy, bool beatMatched) {
    if (chosen != "mix") return chosen;
    const std::string style = bestStyle(fromEnergy, toEnergy, beatMatched);
    const bool same = recent_.size() >= 3 &&
                      std::all_of(recent_.begin(), recent_.end(), [&](const std::string& s) { return s == style; });
    std::string out = style;
    if (same) out = style == "bassswap" ? "filter" : (style == "blend" ? "bassswap" : "blend");
    recent_.push_back(out);
    while (recent_.size() > 3) recent_.pop_front();
    return out;
}

double fold(double bpm) {
    double b = bpm;
    while (b >= 170.0) b /= 2;
    while (b < 85.0) b *= 2;
    return b;
}

std::optional<double> bpmOfPeriod(std::optional<float> period) {
    if (!period || !(*period > 200.f)) return std::nullopt;
    return fold(60000.0 / *period);
}

double distance(double a, double b) {
    const double d = std::fabs(std::log(a / b));
    return std::min(d, std::fabs(d - std::log(2.0)));
}

double djBpm(float periodMs) {
    if (!(periodMs > 0.f)) return 0;
    double bpm = 60000.0 / periodMs;
    // Half-time and double-time readings folded into the usual range (63 → 126, 260 → 130).
    while (bpm < 78.0) bpm *= 2;
    while (bpm > 175.0) bpm /= 2;
    return bpm;
}

double reach(int stretch) { return std::log(1.0 + kt::coerceIn(stretch, 2, 16) / 100.0); }

std::vector<std::string> order(const std::vector<std::string>& keys,
                               const std::function<std::optional<double>(const std::string&)>& bpm,
                               const std::optional<std::string>& start, std::mt19937& rnd) {
    if (keys.size() <= 2) return keys;
    std::map<std::string, double> tempo;
    for (const auto& k : keys) {
        const std::optional<double> t = bpm(k);
        if (t && *t > 20) tempo[k] = fold(*t);
    }
    const bool hasStart = start && std::find(keys.begin(), keys.end(), *start) != keys.end();
    std::vector<std::string> known, unknown;
    for (const auto& k : keys) {
        if (hasStart && k == *start) continue;
        (tempo.count(k) ? known : unknown).push_back(k);
    }
    std::shuffle(known.begin(), known.end(), rnd);
    std::vector<std::string> out;
    out.reserve(keys.size());
    if (hasStart) out.push_back(*start);
    std::uniform_real_distribution<double> jitter(0.0, 0.004);
    if (known.size() <= 24) {
        // Nearest tempo next, from the song playing.
        std::optional<double> cur;
        if (hasStart && tempo.count(*start)) cur = tempo[*start];
        else if (!known.empty()) cur = tempo[known.front()];
        while (!known.empty()) {
            size_t best = 0;
            if (cur) {
                double bestD = 1e9;
                for (size_t k = 0; k < known.size(); k++) {
                    const double d = distance(tempo[known[k]], *cur) + jitter(rnd);
                    if (d < bestD) bestD = d, best = k;
                }
            }
            out.push_back(known[best]);
            cur = tempo[known[best]];
            known.erase(known.begin() + static_cast<std::ptrdiff_t>(best));
        }
    } else {
        const auto bin = [&](const std::string& k) {
            return static_cast<int>(std::floor(std::log(tempo[k] / 85.0) / std::log(1.04)));
        };
        std::map<int, std::vector<std::string>> bins;
        for (const auto& k : known) bins[bin(k)].push_back(k);
        int startBin;
        if (hasStart && tempo.count(*start)) {
            startBin = bin(*start);
        } else {
            auto it = bins.begin();
            std::advance(it, std::uniform_int_distribution<size_t>(0, bins.size() - 1)(rnd));
            startBin = it->first;
        }
        const int lo = bins.begin()->first, hi = bins.rbegin()->first;
        // Each bin's first half on the way up, its second half on the way down.
        const auto half = [&](int b, bool firstHalf) {
            const auto it = bins.find(b);
            if (it == bins.end()) return;
            const auto mid = static_cast<std::ptrdiff_t>((it->second.size() + 1) / 2);
            if (firstHalf) out.insert(out.end(), it->second.begin(), it->second.begin() + mid);
            else out.insert(out.end(), it->second.begin() + mid, it->second.end());
        };
        for (int b = startBin; b <= hi; b++) half(b, true);
        for (int b = hi; b >= lo; b--) half(b, false);
        for (int b = lo; b < startBin; b++) half(b, true);
    }
    std::shuffle(unknown.begin(), unknown.end(), rnd);
    out.insert(out.end(), unknown.begin(), unknown.end());
    return out;
}

std::optional<Plan> plan(const Options& o, const std::optional<Beat>& a, const std::optional<Beat>& b, int64_t pos,
                         int64_t dur, bool sameAlbum, bool spoken, StylePicker& picker, int64_t nextDur) {
    if (spoken || dur <= 0) return std::nullopt;
    const bool automix = o.automix || o.dj;
    if (o.automix && a && b && a->period > 200.f && b->period > 200.f) {
        float ratio = b->period / a->period;
        while (ratio > 1.45f) ratio /= 2.f;
        while (ratio < 0.69f) ratio *= 2.f;
        const float stretch = 1.f + static_cast<float>(kt::coerceIn(o.stretch, 2, 16)) / 100.f;
        if (ratio >= 1.f / stretch && ratio <= stretch) {
            const int64_t fade = toLong(static_cast<float>(kt::coerceIn(o.beats, 4, 64)) * a->period);
            const int64_t last = dur - fade - 1500;
            if (last > 30000 && (nextDur <= 0 || nextDur > fade * 2)) {
                const float bar = 4 * a->period;
                const int64_t k = toLong(std::floor((static_cast<float>(last) - a->phase) / bar));
                const int64_t switchAt = toLong(a->phase + static_cast<float>(k) * bar);
                if (switchAt > pos + 4000) {
                    const int64_t nextStart = toLong(std::fmod(std::fmod(b->phase, b->period) + b->period, b->period));
                    std::string style = picker.pick(o.style, a->energy, b->energy, true);
                    return Plan{switchAt, fade, ratio, nextStart, a->period, std::move(style), true};
                }
            }
        }
    }
    if (!automix) {
        // Automix off: the crossfade setting.
        const int64_t sec = o.crossfadeSec;
        if (sec <= 0 || dur < sec * 2000 + 5000) return std::nullopt;
        if (!o.crossfadeSameAlbum && sameAlbum) return std::nullopt;
        const int64_t switchAt = dur - sec * 1000;
        if (switchAt <= pos + 3500) return std::nullopt;
        return Plan{switchAt, sec * 1000, 1.f, 0, 0.f, "blend", false};
    }
    // Automix: a blend that always fits, in the chosen style.
    const int64_t want = o.crossfadeSec > 0 ? static_cast<int64_t>(o.crossfadeSec) * 1000 : 6000;
    int64_t fade = std::max<int64_t>(std::min({want, dur / 3, nextDur > 0 ? nextDur / 3 : want}), 1500);
    int64_t switchAt = dur - fade;
    if (switchAt <= pos + 1500) {
        // Little of the song left (you skipped in late): blend over what's left.
        switchAt = pos + 1500;
        fade = dur - switchAt;
    }
    if (fade < 800) return std::nullopt;
    std::optional<float> ea, eb;
    if (a) ea = a->energy;
    if (b) eb = b->energy;
    std::string style = picker.pick(o.style, ea, eb, false);
    return Plan{switchAt, fade, 1.f, 0, 0.f, std::move(style), true};
}

void mixAt(const std::string& style, float x, Mix& m) {
    m.inLowCut = 0;
    m.outLowCut = 0;
    m.outHighpassHz = 0;
    m.outEchoSend = 0;
    m.outDry = 1;
    if (style == "bassswap") {
        // The new song comes in without its bass; halfway, the basses swap over on the beat.
        const float swap = kt::coerceIn((x - 0.45f) / 0.1f, 0.f, 1.f);
        m.inLowCut = 1.f - swap;
        m.outLowCut = swap;
        m.inVol = kt::coerceIn(x / 0.35f, 0.f, 1.f);
        m.outVol = 1.f - kt::coerceIn((x - 0.6f) / 0.4f, 0.f, 1.f);
    } else if (style == "filter") {
        // A high-pass sweeps up through the old song as it fades.
        m.outHighpassHz = static_cast<float>(30.0 * std::pow(2000.0 / 30.0, static_cast<double>(x)));
        m.inVol = static_cast<float>(std::sin(x * kPi / 2));
        m.outVol = static_cast<float>(std::cos(x * kPi / 2));
    } else if (style == "echo") {
        // The old song drops out into an echo of its last beats, which dies away under the new one.
        m.outEchoSend = x < 0.22f ? 1.f : 0.f;
        m.outDry = 1.f - kt::coerceIn(x / 0.2f, 0.f, 1.f);
        m.inVol = static_cast<float>(std::sin(x * kPi / 2));
        m.outVol = 1.f;
    } else {
        m.inVol = static_cast<float>(std::sin(x * kPi / 2));
        m.outVol = static_cast<float>(std::cos(x * kPi / 2));
    }
}

} // namespace sonica::automix
