// The time stretch: a tone played at another tempo keeps its pitch and comes out the right length.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "sonica/dsp/stretch.hpp"
#include "sonica/dsp/vocal_cut.hpp"

using namespace sonica;

namespace {

int gFailures = 0;
void check(bool ok, const std::string& what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) gFailures++;
}

constexpr int kRate = 44100;
constexpr double kTestPi = 3.14159265358979323846;

// A 440 Hz tone, seconds long, both channels.
std::vector<float> tone(double seconds) {
    const int n = static_cast<int>(seconds * kRate);
    std::vector<float> s(static_cast<size_t>(n) * 2);
    for (int i = 0; i < n; i++) s[i * 2] = s[i * 2 + 1] = static_cast<float>(0.5 * std::sin(2 * kTestPi * 440.0 * i / kRate));
    return s;
}

// The tone's frequency from its upward zero crossings (left channel), skipping the first and last 10%.
double frequency(const std::vector<float>& s) {
    const size_t n = s.size() / 2, from = n / 10, to = n - n / 10;
    int crossings = 0;
    size_t first = 0, last = 0;
    for (size_t i = from + 1; i < to; i++)
        if (s[(i - 1) * 2] < 0 && s[i * 2] >= 0) {
            if (crossings == 0) first = i;
            last = i;
            crossings++;
        }
    return crossings > 1 ? (crossings - 1) * static_cast<double>(kRate) / (last - first) : 0;
}

std::vector<float> run(double tempo, const std::vector<float>& in) {
    Stretch st;
    st.configure(kRate);
    st.setTempo(tempo);
    std::vector<float> out;
    std::vector<float> buf(4096 * 2);
    for (size_t at = 0; at < in.size() / 2; at += 1000) {
        const int n = static_cast<int>(std::min<size_t>(1000, in.size() / 2 - at));
        st.push(in.data() + at * 2, n);
        int k;
        while ((k = st.pull(buf.data(), 4096)) > 0) out.insert(out.end(), buf.begin(), buf.begin() + k * 2);
    }
    st.drain();
    int k;
    while ((k = st.pull(buf.data(), 4096)) > 0) out.insert(out.end(), buf.begin(), buf.begin() + k * 2);
    return out;
}

} // namespace

int main() {
    const auto in = tone(4.0);
    for (double tempo : {0.5, 0.75, 1.5, 2.0}) {
        const auto out = run(tempo, in);
        const double wantFrames = in.size() / 2 / tempo;
        const double gotFrames = out.size() / 2.0;
        char what[128];
        std::snprintf(what, sizeof what, "tempo %.2f: %.0f frames for %.0f wanted", tempo, gotFrames, wantFrames);
        check(std::fabs(gotFrames - wantFrames) < wantFrames * 0.03, what);
        const double f = frequency(out);
        std::snprintf(what, sizeof what, "tempo %.2f: still 440 Hz (%.1f)", tempo, f);
        check(std::fabs(f - 440.0) < 3.0, what);
        bool finite = true;
        float peak = 0;
        for (float v : out) {
            finite = finite && std::isfinite(v);
            peak = std::max(peak, std::fabs(v));
        }
        std::snprintf(what, sizeof what, "tempo %.2f: no clipping or NaN (peak %.2f)", tempo, peak);
        check(finite && peak < 0.6f, what);
    }
    // Sing mode: a tone in the middle at a voice's pitch is turned down; bass and a tone on one side aren't.
    const auto level = [](double hz, bool centred, float vocals) {
        VocalCut cut;
        cut.configure(kRate);
        std::vector<float> buf(kRate * 2);
        for (int i = 0; i < kRate; i++) {
            const float v = static_cast<float>(0.5 * std::sin(2 * kTestPi * hz * i / kRate));
            buf[i * 2] = v;
            buf[i * 2 + 1] = centred ? v : 0.f;
        }
        cut.process(buf.data(), kRate, vocals);
        double sum = 0;
        for (int i = kRate / 2; i < kRate; i++) sum += buf[i * 2] * buf[i * 2];
        return std::sqrt(sum / (kRate / 2)) / (0.5 / std::sqrt(2.0));
    };
    char what[96];
    std::snprintf(what, sizeof what, "sing mode: a centred 1 kHz tone drops (%.2f of its level)", level(1000, true, 0));
    check(level(1000, true, 0) < 0.15, what);
    std::snprintf(what, sizeof what, "sing mode: centred 40 Hz bass stays (%.2f)", level(40, true, 0));
    check(level(40, true, 0) > 0.75, what);
    std::snprintf(what, sizeof what, "sing mode: a tone on one side mostly stays (%.2f)", level(1000, false, 0));
    check(level(1000, false, 0) > 0.45, what);
    check(std::fabs(level(1000, true, 1) - 1.0) < 0.01, "sing mode at 1: untouched");
    std::printf("%s\n", gFailures ? "FAILED" : "all passed");
    return gFailures ? 1 : 0;
}
