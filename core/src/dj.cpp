// The DJ's sets (dj.hpp), ported from Sonicwave's Dj.kt and DjScript.kt.
#include "dj.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <mutex>
#include <regex>

#include "sonica/automix.hpp"

namespace finstack::dj {

const std::vector<std::string>& plan() {
    static const std::vector<std::string> kPlan = {"onrepeat", "picks", "daily", "mood",  "genre", "rediscover", "fresh",
                                                   "favorites", "picks", "daily", "decade", "mood", "genre", "rediscover"};
    return kPlan;
}

bool playable(const std::string& name, int64_t runtimeMs) {
    static const std::regex kNotSongs(R"(\b(interlude|skit|intro|outro|prelude|intermission|interview|commentary|segue|reprise)\b)",
                                      std::regex::icase);
    if (runtimeMs > 0 && runtimeMs < 100000) return false;
    return !std::regex_search(name, kNotSongs);
}

namespace {

// Picks min to min + spread - 1 songs from pool, at most two per artist, leaning toward what you like (still with
// surprises): each next song drawn with a weight of e^(taste / 2.5).
std::vector<const mixes::Song*> choose(const std::vector<const mixes::Song*>& pool, const mixes::Taste& taste, std::mt19937& rng,
                                       int min = 4, int spread = 3) {
    const size_t size = static_cast<size_t>(min + static_cast<int>(rng() % static_cast<unsigned>(spread)));
    std::vector<const mixes::Song*> left = pool, out;
    std::map<std::string, int> perArtist;
    std::uniform_real_distribution<double> u(0, 1);
    while (out.size() < size && !left.empty()) {
        std::vector<double> w;
        double sum = 0;
        for (const auto* s : left) {
            w.push_back(std::exp(std::clamp(taste.score(*s), -10.0, 10.0) / 2.5));
            sum += w.back();
        }
        double x = u(rng) * sum;
        size_t pick = left.size() - 1;
        for (size_t i = 0; i < w.size(); i++) {
            x -= w[i];
            if (x <= 0) {
                pick = i;
                break;
            }
        }
        const mixes::Song* s = left[pick];
        left.erase(left.begin() + static_cast<std::ptrdiff_t>(pick));
        if (perArtist[s->artistKey] >= 2) continue;
        perArtist[s->artistKey]++;
        out.push_back(s);
    }
    return out;
}

// One of options, not the one said last time in this slot when there's another.
std::string pick(const std::string& slot, const std::vector<std::string>& options, std::mt19937& rng) {
    static std::mutex lock;
    static std::map<std::string, size_t> last;
    std::lock_guard<std::mutex> g(lock);
    if (options.empty()) return "";
    size_t i = rng() % options.size();
    if (options.size() > 1 && last.count(slot) && last[slot] == i) i = (i + 1) % options.size();
    last[slot] = i;
    return options[i];
}

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string withoutMix(const std::string& title) {
    for (const char* end : {" Mix", " mix"})
        if (title.size() > std::string(end).size() && title.compare(title.size() - std::string(end).size(), std::string::npos, end) == 0)
            return title.substr(0, title.size() - std::string(end).size());
    return title;
}

// Why this set: a line about the kind of mix it comes from.
std::string why(const Set& s, std::mt19937& rng) {
    const std::string& title = s.title;
    const std::string noMix = withoutMix(title);
    if (s.kind == "onrepeat")
        return pick("why-onrepeat", {"Okay, so, these are the ones you've had on repeat lately.", "You've been playing these a lot, so... let's run 'em back.",
                                     "Alright, the songs you just can't stop playing right now."}, rng);
    if (s.kind == "picks")
        return pick("why-picks", {"Let's go back to some of your top artists.", "A few from the artists you told me you love.",
                                  "Okay, your favorite artists, coming right up."}, rng);
    if (s.kind == "daily") {
        std::string first = s.subtitle.substr(0, s.subtitle.find(','));
        if (first.empty()) first = "A bit of everything";
        return pick("why-daily", {"Switching to your " + title + ". " + first + " and more.", "Let's dip into your " + title + " for a bit.",
                                  "Some picks from your " + title + " now."}, rng);
    }
    if (s.kind == "mood")
        return pick("why-mood", {"Time for a " + lower(title) + " moment.", "Let's change the vibe a little.",
                                 "I'm feeling something " + lower(noMix) + " right now."}, rng);
    if (s.kind == "genre")
        return pick("why-genre", {"Let's get into some " + noMix + " for a bit.", "Alright, " + noMix + " for a few."}, rng);
    if (s.kind == "rediscover")
        return pick("why-rediscover", {"Here's some stuff you haven't heard in a while.", "Digging into the archives now... you used to play these a lot.",
                                       "A few songs you loved and then kind of forgot about."}, rng);
    if (s.kind == "fresh")
        return pick("why-fresh", {"Some fresh finds now, stuff in your library you haven't played yet.", "Okay, new stuff. Give these a shot.",
                                  "Let's try a few songs you haven't gotten to yet."}, rng);
    if (s.kind == "favorites")
        return pick("why-favorites", {"Straight from your liked songs.", "A few of your favorites, because... why not.", "Your liked songs, back to back."}, rng);
    if (s.kind == "decade")
        return pick("why-decade", {"Throwback time. " + noMix + ", here we go.", "Let's go back to the " + noMix + " for a bit.",
                                   "Taking it back to the " + noMix + "."}, rng);
    if (s.kind == "daylist") return "Back to your daylist.";
    if (s.kind == "shuffle") return "Here's a little bit of everything, honestly.";
    return title.empty() ? "Here's what's next." : "Next up, some " + title + ".";
}

std::string join(const std::vector<std::string>& parts) {
    std::string out;
    for (const auto& p : parts) {
        if (p.empty()) continue;
        if (!out.empty()) out += ' ';
        out += p;
    }
    return out;
}

} // namespace

std::optional<Set> next(const Session& s, const std::vector<mixes::Mix>& mixes,
                        const std::unordered_map<std::string, const mixes::Song*>& songs, const mixes::Taste& taste,
                        const std::function<bool(const std::string& id)>& ok, bool switching, const std::string& avoidKind,
                        const std::set<std::string>& avoidArtists, std::mt19937& rng, int* stepOut) {
    // Something different each time: a switch stays away from every artist in the last three sets (and the song
    // playing), and from the last two kinds it switched to; a normal set from the artists of the set before it.
    std::set<std::string> avoid = avoidArtists;
    if (switching) {
        for (const auto& set : s.recentArtists) avoid.insert(set.begin(), set.end());
    } else if (!s.recentArtists.empty()) {
        avoid.insert(s.recentArtists.back().begin(), s.recentArtists.back().end());
    }
    const auto& kinds = plan();
    // strict: a switch's set must have three songs by other artists (else the artists may come back).
    const auto fromPlan = [&](bool strict) -> std::optional<Set> {
        int step = s.step;
        for (size_t round = 0; round < kinds.size(); round++) {
            const std::string kind = kinds[static_cast<size_t>(step) % kinds.size()];
            step++;
            if (kind == avoidKind || kind == s.kind ||
                (switching && std::find(s.switchKinds.begin(), s.switchKinds.end(), kind) != s.switchKinds.end()))
                continue;
            std::vector<const mixes::Mix*> ofKind;
            for (const auto& m : mixes)
                if (m.kind == kind) ofKind.push_back(&m);
            std::shuffle(ofKind.begin(), ofKind.end(), rng);
            for (const mixes::Mix* mix : ofKind) {
                std::vector<const mixes::Song*> usable, fresh;
                for (const auto& id : mix->songIds) {
                    const auto it = songs.find(id);
                    if (it == songs.end() || s.used.count(id) || !ok(id)) continue;
                    usable.push_back(it->second);
                    if (!avoid.count(it->second->artistKey)) fresh.push_back(it->second);
                }
                if (fresh.size() < 3 && strict) continue;
                const auto& candidates = fresh.size() >= 3 ? fresh : usable;
                if (candidates.size() < 3) continue;
                const auto chosen = choose(candidates, taste, rng);
                if (chosen.size() < 3) continue;
                Set out{mix->kind, mix->title, mix->subtitle, {}, chosen.size(), {}};
                std::set<std::string> in;
                for (const auto* c : chosen) {
                    out.songIds.push_back(c->id);
                    in.insert(c->id);
                    if (std::find(out.artists.begin(), out.artists.end(), c->artistKey) == out.artists.end())
                        out.artists.push_back(c->artistKey);
                }
                // Then the rest of the mix, in its own order.
                for (const auto* c : usable)
                    if (!in.count(c->id)) out.songIds.push_back(c->id);
                if (stepOut) *stepOut = step;
                return out;
            }
        }
        return std::nullopt;
    };
    if (auto set = fromPlan(switching)) return set;
    if (switching)
        if (auto set = fromPlan(false)) return set;
    // Nothing fit the plan (a small or untagged library): a random set from everything.
    std::vector<const mixes::Song*> all;
    for (const auto& [id, song] : songs)
        if (!s.used.count(id)) all.push_back(song);
    std::sort(all.begin(), all.end(), [](const mixes::Song* a, const mixes::Song* b) { return a->id < b->id; });
    std::shuffle(all.begin(), all.end(), rng);
    Set out{"shuffle", "Shuffle", "", {}, 0, {}};
    for (const auto* song : all) {
        if (out.songIds.size() >= 30) break;
        if (taste.avoided(*song) || !ok(song->id)) continue;
        out.songIds.push_back(song->id);
        if (out.songIds.size() <= 5 && std::find(out.artists.begin(), out.artists.end(), song->artistKey) == out.artists.end())
            out.artists.push_back(song->artistKey);
    }
    if (out.songIds.empty()) return std::nullopt;
    out.picked = std::min<size_t>(5, out.songIds.size());
    if (stepOut) *stepOut = s.step;
    return out;
}

void commit(Session& s, const Set& set, bool switching, int step) {
    s.step = step;
    for (size_t i = 0; i < set.picked && i < set.songIds.size(); i++) s.used.insert(set.songIds[i]);
    s.recentArtists.push_back(set.artists);
    while (s.recentArtists.size() > 3) s.recentArtists.pop_front();
    if (switching) {
        s.switchKinds.push_back(set.kind);
        while (s.switchKinds.size() > 2) s.switchKinds.pop_front();
    }
    s.kind = set.kind;
    s.title = set.title;
}

std::vector<std::string> tempoOrder(const std::vector<std::string>& ids, size_t picked,
                                    const std::function<std::optional<double>(const std::string& id)>& bpm, std::mt19937& rng) {
    if (ids.size() < 3) return ids;
    std::map<std::string, double> known;
    for (const auto& id : ids)
        if (const auto t = bpm(id)) known[id] = *t;
    if (known.size() < 3) return ids;
    const auto tempo = [&known](const std::string& id) -> std::optional<double> {
        const auto it = known.find(id);
        return it == known.end() ? std::nullopt : std::optional<double>(it->second);
    };
    picked = std::clamp<size_t>(picked, 1, ids.size());
    const std::vector<std::string> head(ids.begin(), ids.begin() + static_cast<std::ptrdiff_t>(picked));
    const std::vector<std::string> tail(ids.begin() + static_cast<std::ptrdiff_t>(picked), ids.end());
    std::vector<std::string> out = sonica::automix::order(head, tempo, head.front(), rng);
    if (!tail.empty()) {
        // The rest of the mix on from the set's last song (which leads the order, and isn't added again).
        const std::string last = out.back();
        std::vector<std::string> keys{last};
        keys.insert(keys.end(), tail.begin(), tail.end());
        for (const auto& k : sonica::automix::order(keys, tempo, last, rng))
            if (k != last) out.push_back(k);
    }
    return out;
}

std::string switchLine(const Set& set, const std::string& firstTitle, const std::string& firstArtist, std::mt19937& rng) {
    const std::string opener = pick("switch", {"Alright, switching it up.", "Not feeling it? Okay, let's try something else.",
                                               "Okay, new direction.", "Say less. Changing lanes."}, rng);
    const std::string by = firstArtist.empty() ? "" : firstArtist;
    std::vector<std::string> first;
    if (!firstTitle.empty() && !by.empty())
        first = {"Here's " + by + " with " + firstTitle + ".", "Starting you off with " + firstTitle + ", from " + by + ".",
                 "Up first, " + firstTitle + " by " + by + ".", "Let's go. This is " + firstTitle + ".", "Kicking it off with " + by + "."};
    else if (!firstTitle.empty())
        first = {"Up first, " + firstTitle + ".", "Let's go. This is " + firstTitle + "."};
    const std::string last = pick("first", first, rng);
    // About 160 characters (11 s as the PC says them): the reason goes first when it's too long, then the opener.
    std::vector<std::string> kept = {opener, why(set, rng)};
    while (!kept.empty() && join({join(kept), last}).size() > 160) kept.pop_back();
    return join({join(kept), last});
}

} // namespace finstack::dj
