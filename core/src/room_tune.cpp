#include "room_tune.hpp"

#include <algorithm>
#include <cmath>

#include "sonica/dsp/biquad.hpp"
#include "sonica/dsp/eq_math.hpp"

namespace finstack::room_tune {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kMaxBoost = 4.0;
constexpr double kMaxCut = -12.0;

double response(const sonica::AutoEqFilter& f, double hz) {
    sonica::BiquadCoef k{};
    sonica::Biquad::peaking(k, f.fc, f.q, f.gain, 48000.0);
    return sonica::Biquad::magDb(k, hz, 48000.0);
}

std::vector<double> smooth(const std::vector<double>& a, int r) {
    const int n = static_cast<int>(a.size());
    std::vector<double> out(a.size());
    for (int i = 0; i < n; i++) {
        double sum = 0;
        int c = 0;
        for (int j = std::max(0, i - r); j <= std::min(n - 1, i + r); j++) sum += a[j], c++;
        out[i] = sum / c;
    }
    return out;
}

// In-place radix-2 FFT, with the twiddle worked out by recurrence as the Sonica app does it.
void fft(std::vector<double>& re, std::vector<double>& im) {
    const size_t n = re.size();
    size_t j = 0;
    for (size_t i = 1; i < n; i++) {
        size_t bit = n >> 1;
        while (j & bit) j ^= bit, bit >>= 1;
        j ^= bit;
        if (i < j) std::swap(re[i], re[j]), std::swap(im[i], im[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = -2 * kPi / static_cast<double>(len);
        const double wr = std::cos(ang), wi = std::sin(ang);
        for (size_t i = 0; i < n; i += len) {
            double cr = 1, ci = 0;
            for (size_t k = 0; k < len / 2; k++) {
                const size_t a = i + k, b = a + len / 2;
                const double tr = re[b] * cr - im[b] * ci;
                const double ti = re[b] * ci + im[b] * cr;
                re[b] = re[a] - tr, im[b] = im[a] - ti;
                re[a] += tr, im[a] += ti;
                const double nr = cr * wr - ci * wi;
                ci = cr * wi + ci * wr;
                cr = nr;
            }
        }
    }
}

std::string describe(const std::vector<double>& m, size_t lowest) {
    const auto& g = grid();
    std::vector<size_t> usable;
    for (size_t k = 0; k < m.size(); k++)
        if (k >= lowest && g[k] >= 35.f && g[k] <= 8000.f) usable.push_back(k);
    if (usable.empty()) return "Measured.";
    size_t up = usable[0], down = usable[0];
    for (size_t k : usable) {
        if (m[k] > m[up]) up = k;
        if (m[k] < m[down]) down = k;
    }
    const auto hz = [&](size_t k) { return sonica::EqMath::freqLabel(g[k]) + " Hz"; };
    std::vector<std::string> parts;
    if (m[up] > 2.5) parts.push_back("a " + std::to_string(static_cast<int>(std::lround(m[up]))) + " dB bump around " + hz(up));
    if (m[down] < -2.5) parts.push_back("a " + std::to_string(static_cast<int>(std::lround(-m[down]))) + " dB dip around " + hz(down));
    std::string out;
    if (parts.empty()) out = "Your speaker and room already sound quite even.";
    else {
        out = "Found " + parts[0];
        for (size_t i = 1; i < parts.size(); i++) out += " and " + parts[i];
        out += ". Evening it out.";
    }
    if (lowest > 0) out += " Your speaker plays down to about " + hz(lowest) + ".";
    return out;
}

} // namespace

const std::vector<float>& grid() {
    static const std::vector<float> g = [] {
        std::vector<float> v(120);
        for (int i = 0; i < 120; i++) v[i] = static_cast<float>(20.0 * std::pow(1000.0, i / 119.0));
        return v;
    }();
    return g;
}

std::vector<double> sweep() {
    const int n = kSweepSamples;
    const double f1 = 20.0, f2 = 20000.0, seconds = 6.0;
    const double k = std::log(f2 / f1);
    const int fade = kRate / 20;
    std::vector<double> out(n);
    for (int i = 0; i < n; i++) {
        const double t = static_cast<double>(i) / kRate;
        const double phase = 2 * kPi * f1 * seconds / k * (std::exp(t / seconds * k) - 1);
        const double env = std::min(1.0, std::min(static_cast<double>(i) / fade, static_cast<double>(n - 1 - i) / fade));
        out[i] = 0.35 * env * std::sin(phase);
    }
    return out;
}

std::vector<double> power(const std::vector<double>& x, size_t size) {
    std::vector<double> re(size, 0.0), im(size, 0.0);
    std::copy(x.begin(), x.begin() + static_cast<std::ptrdiff_t>(std::min(x.size(), size)), re.begin());
    fft(re, im);
    std::vector<double> out(size / 2);
    for (size_t i = 0; i < size / 2; i++) out[i] = re[i] * re[i] + im[i] * im[i];
    return out;
}

std::vector<sonica::AutoEqFilter> fit(const std::vector<double>& goal, int maxFilters, double minDb) {
    const auto& g = grid();
    std::vector<double> left = goal;
    std::vector<sonica::AutoEqFilter> out;
    for (int n = 0; n < maxFilters; n++) {
        size_t k = 0;
        for (size_t i = 1; i < left.size(); i++)
            if (std::fabs(left[i]) > std::fabs(left[k])) k = i;
        const double gain = left[k];
        if (std::fabs(gain) < minDb) break;
        const double sign = gain > 0 ? 1 : -1;
        size_t lo = k, hi = k;
        while (lo > 0 && left[lo - 1] * sign >= std::fabs(gain) / 2) lo--;
        while (hi < left.size() - 1 && left[hi + 1] * sign >= std::fabs(gain) / 2) hi++;
        const double octaves = std::max(static_cast<double>(hi - lo + 1) / 12.0, 1.0 / 6.0);
        const double q = std::sqrt(std::pow(2.0, octaves)) / (std::pow(2.0, octaves) - 1);
        sonica::AutoEqFilter f{"PK", g[k], static_cast<float>(gain), std::clamp(static_cast<float>(q), 0.4f, 8.f)};
        out.push_back(f);
        for (size_t i = 0; i < left.size(); i++) left[i] -= response(f, g[i]);
    }
    return out;
}

Result analyze(const std::vector<double>& recording, const std::vector<double>& played, const std::string& routeName) {
    const auto& g = grid();
    if (recording.size() <= static_cast<size_t>(kPre)) throw TooQuiet();
    size_t size = 1;
    while (size < recording.size()) size *= 2;
    const auto r = power(recording, size);
    const auto s = power(played, size);
    const size_t noiseLen = static_cast<size_t>(kPre * 0.9);
    size_t nSize = 1;
    while (nSize < noiseLen) nSize *= 2;
    const auto noise = power(std::vector<double>(recording.begin(), recording.begin() + static_cast<std::ptrdiff_t>(noiseLen)), nSize);
    const double binHz = static_cast<double>(kRate) / size, nBinHz = static_cast<double>(kRate) / nSize;
    std::vector<double> measured(g.size()), snr(g.size());
    const double step = std::pow(2.0, 1 / 12.0);
    for (size_t k = 0; k < g.size(); k++) {
        const double lo = g[k] / step, hi = g[k] * step;
        double rp = 0, sp = 0, np = 0;
        for (long b = std::max(1L, static_cast<long>(lo / binHz)); b <= std::min(static_cast<long>(hi / binHz), static_cast<long>(size / 2 - 1)); b++)
            rp += r[b], sp += s[b];
        for (long b = std::max(1L, static_cast<long>(lo / nBinHz)); b <= std::min(static_cast<long>(hi / nBinHz), static_cast<long>(nSize / 2 - 1)); b++)
            np += noise[b];
        // Noise power over the whole recording's length, in the recording's FFT units.
        const double npAll = np * (static_cast<double>(size) / nSize) * (static_cast<double>(recording.size()) / noiseLen);
        measured[k] = 10 * std::log10(std::max(rp, 1e-20) / std::max(sp, 1e-20));
        snr[k] = 10 * std::log10(std::max(rp, 1e-20) / std::max(npAll, 1e-20));
    }
    // 0 dB = the average from 250 Hz to 2.5 kHz.
    double ref = 0, heard = 0;
    int nRef = 0, nHeard = 0;
    for (size_t k = 0; k < g.size(); k++) {
        if (g[k] >= 250.f && g[k] <= 2500.f) ref += measured[k], nRef++;
        if (g[k] >= 200.f && g[k] <= 4000.f) heard += snr[k], nHeard++;
    }
    ref /= nRef;
    heard /= nHeard;
    for (auto& m : measured) m -= ref;
    if (heard < 12) throw TooQuiet();
    const auto shown = smooth(measured, 2);

    // What to aim for: flat, easing down a little above 1 kHz (how a good speaker sounds in a room).
    size_t lowest = 0;
    for (size_t k = 0; k < g.size(); k++)
        if (g[k] >= 30.f && shown[k] > -10) {
            lowest = k;
            break;
        }
    std::vector<double> want(g.size());
    for (size_t k = 0; k < g.size(); k++) {
        const double f = g[k];
        const double target = f > 1000.0 ? -0.8 * std::log(f / 1000.0) / std::log(2.0) : 0.0;
        double c = std::clamp(target - shown[k], kMaxCut, kMaxBoost);
        if (k < lowest || f < 35.0) c = 0;
        if (snr[k] < 10) c = 0;
        if (f > 8000.0) c *= std::clamp(1 - std::log(f / 8000.0) / std::log(2.0), 0.0, 1.0);
        want[k] = c;
    }
    const auto goal = smooth(want, 2);
    Result out;
    out.profile.filters = fit(goal);
    std::vector<double> applied(g.size(), 0.0);
    double peak = -1e9;
    for (size_t k = 0; k < g.size(); k++) {
        for (const auto& f : out.profile.filters) applied[k] += response(f, g[k]);
        peak = std::max(peak, applied[k]);
    }
    std::string name = routeName;
    for (char& c : name)
        if (c == '\t' || c == ';' || c == ',' || c == '\n') c = ' ';
    out.profile.name = "Room tuning: " + name;
    out.profile.source = "measured in your room";
    out.profile.preamp = static_cast<float>(-std::max(0.0, peak));
    for (size_t k = 0; k < g.size(); k++) {
        out.measured.push_back(static_cast<float>(shown[k]));
        out.corrected.push_back(static_cast<float>(shown[k] + applied[k]));
    }
    out.summary = describe(shown, lowest);
    return out;
}

} // namespace finstack::room_tune
