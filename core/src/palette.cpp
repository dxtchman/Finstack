// A song's colours from its cover, as the Sonica app picks them: the cover's most vivid colour that's common
// enough, then up to two clearly different ones (not grey), ordered to sweep smoothly round the colour wheel,
// lifted when dark so they show on the dark player, and never all alike.
#include "palette.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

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

} // namespace finstack::palette
