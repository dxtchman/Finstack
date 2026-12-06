// Automix, shared by every app: the blend styles and how one is picked, tempo folding, planning each change
// between two songs (where to switch, how long, how much to stretch the tempo) and the volume and effect curves
// during a blend. Double and half time count as the same tempo (a 70 BPM song mixes with a 140 one).
//
// Translated from shared/common/com/andy/jellywave/AutomixCore.kt, with the same arithmetic in the same
// precision, so a plan comes out the same on every platform.
#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace sonica::automix {

/** A blend style as the settings show it: its id, its name, and what it sounds like. */
struct Style {
    const char* id;
    const char* name;
    const char* help;
};

/** The styles in the order the settings list them, "mix" (the best for each change) last. */
const std::vector<Style>& styles();
/** A style's name ("Bass swap"); "Smooth blend" for anything unknown. */
std::string styleName(const std::string& id);
/** What a style does, for the note under the settings' choice. */
std::string styleHelp(const std::string& id);

/**
 * How a DJ would move between two songs, from their energy (0 calm … 1 intense; below 0 = unknown) and whether
 * the beats line up: energetic songs on matched beats swap their basses; a big song into a calmer one fades out
 * under a rising filter; when the beats don't line up, energetic songs leave on an echo; quiet songs blend.
 */
std::string bestStyle(std::optional<float> from, std::optional<float> to, bool beatMatched);

/** Picks styles for one listener: the chosen one, or with "mix" the best, never the same more than three times
 *  running. */
class StylePicker {
public:
    std::string pick(const std::string& chosen, std::optional<float> fromEnergy, std::optional<float> toEnergy,
                     bool beatMatched);

private:
    std::deque<std::string> recent_;
};

/** A tempo folded into 85–170 BPM. */
double fold(double bpm);
/** A song's tempo from its beat length in ms, folded, or nothing if it hasn't been measured. */
std::optional<double> bpmOfPeriod(std::optional<float> period);
/** How far apart two (folded) tempos are, as a fraction: 0.05 = 5%. */
double distance(double a, double b);
/** A beat length in ms as a tempo counted the way DJs do (78–175 BPM: a song measured at half time, 63, is 126);
 *  0 when there's no beat. */
double djBpm(float periodMs);

/**
 * keys in an order that mixes, starting with start when it's there. Small lists (a DJ set) are chained nearest
 * tempo first. Big ones (shuffling a whole library) go through tempo bins 4% wide: up from the starting tempo, all
 * the way down, then back up to it, so every neighbour is in the same or the next bin. Songs with no measured tempo
 * go last. Shuffled within each step, so it's different every time. bpm: a song's tempo (folded here), or nothing.
 */
std::vector<std::string> order(const std::vector<std::string>& keys,
                               const std::function<std::optional<double>(const std::string&)>& bpm,
                               const std::optional<std::string>& start, std::mt19937& rnd);

/** What's known about a song for mixing: beat length and the time of one beat (ms), energy 0–1. */
struct Beat {
    float period = 0;
    float phase = 0;
    float energy = -1;
};

/**
 * A planned change. switchAt is where in the old song the blend starts, fadeMs how long it lasts, ratio the tempo
 * the new song starts at (to match the old one), nextStart where in the new song it starts.
 */
struct Plan {
    int64_t switchAt = 0;
    int64_t fadeMs = 0;
    float ratio = 1;
    int64_t nextStart = 0;
    float beatPeriod = 0;
    std::string style = "blend";
    bool automix = false;
    bool beatMatched() const { return beatPeriod > 0; }
};

/** The settings a plan needs. */
struct Options {
    /** Automix on (beat matching and blends). */
    bool automix = false;
    /** Blend length in beats (8, 16, 32). */
    int beats = 16;
    /** How far the tempo may be stretched, in percent. */
    int stretch = 8;
    /** Crossfade length in seconds when not beat-matched (0 = back to back). */
    int crossfadeSec = 0;
    bool crossfadeSameAlbum = false;
    /** The DJ is on: it always blends. */
    bool dj = false;
    /** The chosen style, or "mix". */
    std::string style = "blend";
};

/** How far a tempo may be nudged with stretch percent, as a distance (see distance()): whether two songs blend. */
double reach(int stretch);

/**
 * Plans the change from the current song into the next. pos is where the current song is now, dur its length,
 * nextDur the next one's (0 if unknown). Nothing means back to back (gapless, no blend).
 *
 * With Automix on (or the DJ) every change blends: beat-matched when both tempos are known and close enough,
 * otherwise a blend fitted to the songs. Only spoken word is never blended. With Automix off it's the crossfade
 * setting (off = gapless), which leaves albums seamless unless crossfading albums is on.
 */
std::optional<Plan> plan(const Options& o, const std::optional<Beat>& a, const std::optional<Beat>& b, int64_t pos,
                         int64_t dur, bool sameAlbum, bool spoken, StylePicker& picker, int64_t nextDur = 0);

/** The two songs' volumes and the effects at one point through a blend. */
struct Mix {
    float inVol = 0;
    float outVol = 1;
    /** Bass cut on the new song and the old one (bass swap). */
    float inLowCut = 0;
    float outLowCut = 0;
    /** High-pass on the old song (filter sweep), 0 = off. */
    float outHighpassHz = 0;
    /** Echo on the old song (echo out). */
    float outEchoSend = 0;
    float outDry = 1;
};

/** The volumes and effects at x (0 → 1) through a blend in style. */
void mixAt(const std::string& style, float x, Mix& m);

} // namespace sonica::automix
