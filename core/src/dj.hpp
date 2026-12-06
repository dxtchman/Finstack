// The DJ's sets, as Sonicwave's DJ makes them: each set a different kind of mix from the last, "Switch it up" going
// somewhere new every time (never the last two kinds it switched to, none of the artists of the last three sets).
#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "finstack/json.hpp"
#include "mixes.hpp"

namespace finstack::dj {

// One DJ session: what it played and where it went.
struct Session {
    uint64_t id = 0;                                     // a set made ahead belongs to one session
    std::set<std::string> used;                          // songs the sets started with, never again this session
    int step = 0;                                        // where it is in the plan
    std::deque<std::vector<std::string>> recentArtists;  // the artists of the last three sets, newest last
    std::deque<std::string> switchKinds;                 // the kinds of the last two switches, newest last
    std::string kind, title;                             // the set playing
};

// A set: a few songs picked from a mix, then the rest of that mix so the DJ keeps going that way.
struct Set {
    std::string kind, title, subtitle;
    std::vector<std::string> songIds;
    size_t picked = 0;                 // how many of songIds are the set itself (the rest is its mix)
    std::vector<std::string> artists;  // the set's artists (mixes::artistKeyOf)
};

// The order the DJ goes through the kinds of mix (Sonicwave's plan).
const std::vector<std::string>& plan();

// Songs the DJ plays: no interludes, skits or tracks under 1:40 (talking over them sounds broken).
bool playable(const std::string& name, int64_t runtimeMs);

// The next set for session s from the For You mixes. switching: "Switch it up" (not avoidKind, not the last two kinds
// switched to, none of the artists in avoidArtists or the last three sets); otherwise away from the last set's
// artists. ok: whether the DJ may play a song (playable, not left out). Nothing when no mix has three songs left.
// Doesn't change the session: commit() does, once the set is played.
std::optional<Set> next(const Session& s, const std::vector<mixes::Mix>& mixes,
                        const std::unordered_map<std::string, const mixes::Song*>& songs, const mixes::Taste& taste,
                        const std::function<bool(const std::string& id)>& ok, bool switching, const std::string& avoidKind,
                        const std::set<std::string>& avoidArtists, std::mt19937& rng, int* stepOut = nullptr);

// Records a set as played: its songs used, its artists the newest of the last three sets, a switch's kind kept.
void commit(Session& s, const Set& set, bool switching, int step);

// A set in an order that mixes (Automix's "Pick songs that mix", through the engine's tempo order): ids[0], the
// song the DJ opens with, stays first; the rest of the set (the first `picked`) follows nearest tempo first, then the
// rest of its mix on from where the set ends. Left as it is with fewer than three tempos known. bpm: a song's tempo
// from the analyzer, or nothing.
std::vector<std::string> tempoOrder(const std::vector<std::string>& ids, size_t picked,
                                    const std::function<std::optional<double>(const std::string& id)>& bpm, std::mt19937& rng);

// What the DJ says after "Switch it up": an opener, why this set, and the first song (Sonicwave's lines, about 11 s).
std::string switchLine(const Set& set, const std::string& firstTitle, const std::string& firstArtist, std::mt19937& rng);

} // namespace finstack::dj
