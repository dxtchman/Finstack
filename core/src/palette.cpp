// A song's colours from its cover, as the Sonica app picks them: the cover's most vivid colour that's common
// enough, then up to two clearly different ones (not grey), ordered to sweep smoothly round the colour wheel,
// lifted when dark so they show on the dark player, and never all alike.
#include "palette.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <optional>

namespace finstack::palette {
namespace {

struct Hsl {
    float h = 0, s = 0, l = 0;
};

struct Rgb {
    float r = 0, g = 0, b = 0;  // 0..1
};

Rgb fromArgb(uint32_t c) {
    return Rgb{((c >> 16) & 0xff) / 255.f, ((c >> 8) & 0xff) / 255.f, (c & 0xff) / 255.f};
}

Hsl toHsl(Rgb c) {
    const float mx = std::max({c.r, c.g, c.b}), mn = std::min({c.r, c.g, c.b});
    Hsl o;
    o.l = (mx + mn) / 2;
    const float d = mx - mn;
    if (d < 1e-6f) return o;
    o.s = o.l > 0.5f ? d / (2 - mx - mn) : d / (mx + mn);
    if (mx == c.r) o.h = std::fmod((c.g - c.b) / d + 6.f, 6.f);
    else if (mx == c.g) o.h = (c.b - c.r) / d + 2;
    else o.h = (c.r - c.g) / d + 4;
    o.h *= 60;
    return o;
}

Rgb fromHsl(Hsl h) {
    const float c = (1 - std::fabs(2 * h.l - 1)) * h.s;
    const float x = c * (1 - std::fabs(std::fmod(h.h / 60.f, 2.f) - 1));
    const float m = h.l - c / 2;
    float r = 0, g = 0, b = 0;
    const int sector = static_cast<int>(h.h / 60) % 6;
    switch (sector) {
    case 0: r = c, g = x; break;
    case 1: r = x, g = c; break;
    case 2: g = c, b = x; break;
    case 3: g = x, b = c; break;
    case 4: r = x, b = c; break;
    default: r = c, b = x; break;
    }
    return Rgb{r + m, g + m, b + m};
}

float luminance(Rgb c) {
    const auto lin = [](float v) { return v <= 0.03928f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    return 0.2126f * lin(c.r) + 0.7152f * lin(c.g) + 0.0722f * lin(c.b);
}

float hueGap(const Hsl& a, const Hsl& b) {
    const float d = std::fabs(a.h - b.h);
    return std::min(d, 360 - d);
}

Rgb mix(Rgb a, Rgb b, float t) { return Rgb{a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }

std::string hex(Rgb c) {
    const auto v = [](float x) { return static_cast<int>(std::lround(std::clamp(x, 0.f, 1.f) * 255)); };
    char buf[8];
    std::snprintf(buf, sizeof buf, "#%02x%02x%02x", v(c.r), v(c.g), v(c.b));
    return buf;
}

} // namespace

std::vector<std::string> pick(const std::vector<uint32_t>& argb) {
    // Colours counted in buckets of 5 bits a channel, ignoring see-through pixels.
    struct Bucket {
        double r = 0, g = 0, b = 0;
        int count = 0;
    };
    std::map<uint32_t, Bucket> buckets;
    int seen = 0;
    for (uint32_t c : argb) {
        if (((c >> 24) & 0xff) < 128) continue;
        const uint32_t key = ((c >> 19) & 0x1f) << 10 | ((c >> 11) & 0x1f) << 5 | ((c >> 3) & 0x1f);
        Bucket& b = buckets[key];
        const Rgb rgb = fromArgb(c);
        b.r += rgb.r, b.g += rgb.g, b.b += rgb.b;
        b.count++;
        seen++;
    }
    if (seen == 0) return {};
    struct Swatch {
        Rgb rgb;
        Hsl hsl;
        double share = 0;
        double score = 0;
    };
    std::vector<Swatch> swatches;
    double most = 0;
    for (const auto& [key, b] : buckets) {
        Swatch s;
        s.rgb = Rgb{static_cast<float>(b.r / b.count), static_cast<float>(b.g / b.count), static_cast<float>(b.b / b.count)};
        s.hsl = toHsl(s.rgb);
        s.share = static_cast<double>(b.count) / seen;
        most = std::max(most, s.share);
        swatches.push_back(s);
    }
    // Android Palette's "vibrant" targets: saturated, mid lightness, then how common (weights 0.24, 0.52, 0.24).
    // A colour must be at least a little saturated and not near black or white to be vivid; when none is, the
    // muted then the commonest colour stands in.
    const auto score = [&](const Swatch& s, float satTarget, float lightTarget) {
        return 0.24 * (1 - std::fabs(s.hsl.s - satTarget)) + 0.52 * (1 - std::fabs(s.hsl.l - lightTarget)) +
               0.24 * (s.share / most);
    };
    const auto vivid = [](const Swatch& s) { return s.hsl.s >= 0.35f && s.hsl.l >= 0.25f && s.hsl.l <= 0.8f && s.share >= 0.004; };
    const auto muted = [](const Swatch& s) { return s.hsl.s >= 0.12f && s.hsl.l >= 0.2f && s.hsl.l <= 0.8f && s.share >= 0.004; };
    const bool anyVivid = std::any_of(swatches.begin(), swatches.end(), vivid);
    const bool anyMuted = std::any_of(swatches.begin(), swatches.end(), muted);
    for (auto& s : swatches) {
        if (anyVivid) s.score = vivid(s) ? score(s, 1.0f, 0.5f) : -1 + s.share;
        else if (anyMuted) s.score = muted(s) ? score(s, 0.3f, 0.5f) : -1 + s.share;
        else s.score = s.share;
    }
    std::sort(swatches.begin(), swatches.end(), [](const Swatch& a, const Swatch& b) { return a.score > b.score; });
    const Swatch first = swatches.front();
    std::vector<Swatch> picked{first};
    for (const auto& s : swatches) {
        if (picked.size() == 3) break;
        if (s.hsl.s < 0.22f || s.share < 0.01) continue;
        if (hueGap(s.hsl, first.hsl) < 28 ||
            std::any_of(picked.begin() + 1, picked.end(), [&](const Swatch& p) { return hueGap(p.hsl, s.hsl) < 28; }))
            continue;
        picked.push_back(s);
    }
    // Two others: the order that sweeps most smoothly round the wheel.
    if (picked.size() == 3 && hueGap(first.hsl, picked[2].hsl) + hueGap(picked[2].hsl, picked[1].hsl) <
                                  hueGap(first.hsl, picked[1].hsl) + hueGap(picked[1].hsl, picked[2].hsl))
        std::swap(picked[1], picked[2]);

    // Lifted when dark; never all alike (then the main one's neighbours round the wheel join it).
    std::vector<Rgb> colours;
    for (const auto& s : picked) colours.push_back(luminance(s.rgb) < 0.25f ? mix(s.rgb, Rgb{1, 1, 1}, 0.45f) : s.rgb);
    if (colours.size() < 2) {
        Hsl h = toHsl(colours[0]);
        Hsl a = h, b = h;
        a.h = std::fmod(h.h + 30, 360.f);
        b.h = std::fmod(h.h + 60, 360.f);
        colours.push_back(mix(fromHsl(a), Rgb{1, 1, 1}, 0.12f));
        colours.push_back(mix(fromHsl(b), Rgb{1, 1, 1}, 0.25f));
    }
    std::vector<std::string> out;
    for (const auto& c : colours) out.push_back(hex(c));
    return out;
}

// ---------------------------------------------------------------- the song's colours (Sonicwave's SongGradient)

namespace {

struct Hsv {
    double h = 0, s = 0, v = 0;
};

constexpr int kBins = 36;
constexpr double kPi = 3.14159265358979323846;
// Below this much colour per pixel (on average), a cover counts as grey.
constexpr double kColorful = 0.012;
// A second or third colour counts when it's at least this strong next to the cover's main one.
constexpr double kMinor = 0.12;
// How far apart round the wheel (degrees) the colours a song sweeps between must be, at least and at most.
constexpr double kApart = 35.0, kReach = 130.0;

double deg(double rad) { return std::fmod(rad * 180 / kPi + 360, 360); }

double gap(double a, double b) {
    const double d = std::fmod(std::fabs(a - b), 360.0);
    return d > 180 ? 360 - d : d;
}

uint32_t rgbOf(double h, double s0, double v0) {
    const double s = std::clamp(s0, 0.0, 1.0), v = std::clamp(v0, 0.0, 1.0);
    const double hh = std::fmod(std::fmod(h, 360.0) + 360, 360.0) / 60;
    const double f = hh - std::floor(hh);
    const double p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    double r = 0, g = 0, b = 0;
    switch (static_cast<int>(hh) % 6) {
    case 0: r = v, g = t, b = p; break;
    case 1: r = q, g = v, b = p; break;
    case 2: r = p, g = v, b = t; break;
    case 3: r = p, g = q, b = v; break;
    case 4: r = t, g = p, b = v; break;
    default: r = v, g = p, b = q; break;
    }
    const auto c = [](double x) { return static_cast<uint32_t>(static_cast<int>(x * 255 + 0.5)); };
    return 0xff000000u | c(r) << 16 | c(g) << 8 | c(b);
}

double lum(uint32_t argb) {
    const auto lin = [](uint32_t c) {
        const double x = c / 255.0;
        return x <= 0.03928 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * lin(argb >> 16 & 255) + 0.7152 * lin(argb >> 8 & 255) + 0.0722 * lin(argb & 255);
}

std::string hexOf(uint32_t argb) {
    char buf[8];
    std::snprintf(buf, sizeof buf, "#%02x%02x%02x", static_cast<unsigned>(argb >> 16 & 255), static_cast<unsigned>(argb >> 8 & 255),
                  static_cast<unsigned>(argb & 255));
    return buf;
}

// A cover colour made to glow on the dark player: rich, bright, and light enough to stand out.
uint32_t show(const Hsv& c) {
    double s = std::clamp(c.s * 1.25, 0.6, 0.8);
    const double v = std::clamp(c.v, 0.9, 1.0);
    uint32_t rgb = rgbOf(c.h, s, v);
    while (lum(rgb) < 0.2 && s > 0.4) {
        s -= 0.03;
        rgb = rgbOf(c.h, s, v);
    }
    return rgb;
}

std::vector<std::string> three(uint32_t a, uint32_t b, uint32_t c) { return {hexOf(a), hexOf(b), hexOf(c)}; }

// A grey cover with a warm or cool cast: like light on metal, from that cast to a pearly white to its opposite.
std::vector<std::string> tinted(double h) { return three(rgbOf(h, 0.42, 0.95), rgbOf(h + 15, 0.13, 1.0), rgbOf(h + 180, 0.24, 0.95)); }

// A black-and-white cover: cool steel to a pearly white to warm champagne, like light on chrome.
std::vector<std::string> chrome() { return three(rgbOf(212.0, 0.34, 0.95), rgbOf(250.0, 0.08, 1.0), rgbOf(36.0, 0.32, 0.97)); }

// Whether hue h lies on the short way round from a to b, clear of both ends.
bool within(double h, double a, double b) { return gap(a, h) >= 20 && gap(h, b) >= 20 && std::fabs(gap(a, h) + gap(h, b) - gap(a, b)) < 1; }

// The shade halfway between two colours, the short way round the wheel.
Hsv between(const Hsv& a, const Hsv& b) {
    double d = std::fmod(b.h - a.h, 360.0);
    if (d > 180) d -= 360;
    if (d < -180) d += 360;
    return Hsv{a.h + d / 2, (a.s + b.s) / 2, (a.v + b.v) / 2};
}

} // namespace

std::vector<std::string> song(const std::vector<uint32_t>& pixels) {
    double w[kBins] = {}, cx[kBins] = {}, cy[kBins] = {}, ss[kBins] = {}, sv[kBins] = {};
    int seen = 0, lit = 0;
    double fx = 0, fy = 0;
    for (uint32_t px : pixels) {
        if ((px >> 24) < 128) continue;
        seen++;
        const double r = (px >> 16 & 255) / 255.0, g = (px >> 8 & 255) / 255.0, b = (px & 255) / 255.0;
        const double max = std::max({r, g, b}), d = max - std::min({r, g, b});
        if (max < 0.12) continue;
        if (max >= 0.2) lit++;
        if (d <= 0.0) continue;
        const double s = d / max;
        double h = max == r ? 60 * std::fmod((g - b) / d, 6.0) : max == g ? 60 * ((b - r) / d + 2) : 60 * ((r - g) / d + 4);
        h = std::fmod(h + 360, 360.0);
        const double rad = h * kPi / 180;
        // A grey cover's faint tint: averaged as directions round the wheel, so random speckle cancels out.
        if (max >= 0.2) fx += std::cos(rad) * s, fy += std::sin(rad) * s;
        if (s >= 0.2 && max >= 0.22 && d >= 0.1) {
            const int i = std::clamp(static_cast<int>(h / (360.0 / kBins)), 0, kBins - 1);
            w[i] += d, cx[i] += std::cos(rad) * d, cy[i] += std::sin(rad) * d, ss[i] += s * d, sv[i] += max * d;
        }
    }
    if (seen == 0) return chrome();
    double total = 0;
    for (double x : w) total += x;
    if (total / seen < kColorful) {
        const double tint = lit == 0 ? 0.0 : std::hypot(fx, fy) / lit;
        return tint >= 0.025 ? tinted(deg(std::atan2(fy, fx))) : chrome();
    }
    double sm[kBins];
    for (int i = 0; i < kBins; i++) sm[i] = w[(i + kBins - 1) % kBins] * 0.5 + w[i] + w[(i + 1) % kBins] * 0.5;
    std::vector<int> peaks;
    for (int i = 0; i < kBins; i++)
        if (sm[i] > 0 && sm[i] >= sm[(i + kBins - 1) % kBins] && sm[i] > sm[(i + 1) % kBins]) peaks.push_back(i);
    std::stable_sort(peaks.begin(), peaks.end(), [&](int a, int b) { return sm[a] > sm[b]; });
    if (peaks.empty()) return chrome();
    const double top = sm[peaks[0]];
    // Each strong enough colour: its average shade, and how much of the cover it is (next to the biggest).
    struct Found {
        Hsv c;
        double share = 0;
    };
    std::vector<Found> found;
    for (int i : peaks) {
        if (sm[i] < top * kMinor) continue;
        double tw = 0, tx = 0, ty = 0, ts = 0, tv = 0;
        for (int k = -1; k <= 1; k++) {
            const int j = (i + k + kBins) % kBins;
            tw += w[j], tx += cx[j], ty += cy[j], ts += ss[j], tv += sv[j];
        }
        found.push_back(Found{Hsv{deg(std::atan2(ty, tx)), ts / tw, tv / tw}, sm[i] / top});
    }
    // The main colour is the most vivid one with real presence (like the cover's "vibrant" colour), not just the biggest.
    size_t main = 0;
    for (size_t i = 1; i < found.size(); i++) {
        const auto vivid = [&](size_t k) { return std::sqrt(found[k].share) * found[k].c.s * found[k].c.s; };
        if (vivid(i) > vivid(main)) main = i;
    }
    const Hsv m = found[main].c;
    // It sweeps to the strongest other colour within a third of the way round the wheel, preferring one further along
    // (more of a sweep); with none, along to its own neighbours (orange → yellow → green).
    std::optional<size_t> far;
    for (size_t i = 0; i < found.size(); i++) {
        const double g = gap(found[i].c.h, m.h);
        if (g < kApart || g > kReach) continue;
        if (!far || found[i].share * g > found[*far].share * gap(found[*far].c.h, m.h)) far = i;
    }
    if (!far) return three(show(m), show(Hsv{m.h + 25, m.s, m.v}), show(Hsv{m.h + 50, m.s, m.v}));
    const Hsv f = found[*far].c;
    // A real colour of the cover partway between them makes the middle; otherwise the shade halfway.
    std::optional<Hsv> mid;
    for (size_t i = 0; i < found.size() && !mid; i++)
        if (i != main && i != *far && within(found[i].c.h, m.h, f.h)) mid = found[i].c;
    return three(show(m), show(mid ? *mid : between(m, f)), show(f));
}

} // namespace finstack::palette
