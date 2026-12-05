#include <functional>
#include <optional>
#include <unordered_map>
#include <map>
#include <cmath>
#include <algorithm>

#include "finstack/music.hpp"

namespace finstack {

const char* repeatId(MusicQueue::Repeat r) {
    switch (r) {
    case MusicQueue::Repeat::All: return "all";
    case MusicQueue::Repeat::One: return "one";
    default: return "off";
    }
}

std::optional<MusicQueue::Repeat> repeatFromId(const std::string& id) {
    if (id == "off") return MusicQueue::Repeat::Off;
    if (id == "all") return MusicQueue::Repeat::All;
    if (id == "one") return MusicQueue::Repeat::One;
    return std::nullopt;
}

MusicQueue::MusicQueue() : rng_(std::random_device{}()) {}

std::string MusicQueue::newId() { return "e" + std::to_string(nextId_++); }

int MusicQueue::positionOf(const std::string& id) const {
    const auto& o = playOrder();
    const auto it = std::find(o.begin(), o.end(), id);
    return it == o.end() ? -1 : static_cast<int>(it - o.begin());
}

void MusicQueue::reshuffle() {
    // The song playing stays first; everything else is mixed up after it.
    shuffled_.clear();
    if (!current_.empty()) shuffled_.push_back(current_);
    std::vector<std::string> rest;
    for (const auto& id : original_)
        if (id != current_) rest.push_back(id);
    std::shuffle(rest.begin(), rest.end(), rng_);
    shuffled_.insert(shuffled_.end(), rest.begin(), rest.end());
}

namespace {
// A tempo folded into 85–170 BPM (double and half time count as the same tempo).
double foldBpm(double b) {
    while (b >= 170.0) b /= 2;
    while (b < 85.0) b *= 2;
    return b;
}
double tempoDistance(double a, double b) {
    const double d = std::abs(std::log(a / b));
    return std::min(d, std::abs(d - std::log(2.0)));
}
} // namespace

void MusicQueue::arrange(const std::function<std::optional<double>(const Json& song)>& bpm) {
    if (!shuffle_ || shuffled_.size() <= 2) return;
    // Sonica's AutomixCore.order: small sets chained nearest tempo first; big ones through tempo bins 4% wide, up
    // from the starting tempo, down to the slowest, then back up, so neighbours are always in the same or the next
    // bin. Shuffled within each step, so it's different every time.
    std::unordered_map<std::string, double> tempo;
    std::vector<std::string> known, unknown;
    const std::string first = current_;
    for (const auto& id : shuffled_) {
        const auto e = entries_.find(id);
        std::optional<double> t = e == entries_.end() ? std::nullopt : bpm(e->second.song);
        if (t && *t > 20) tempo[id] = foldBpm(*t);
        if (id == first) continue;
        (tempo.count(id) ? known : unknown).push_back(id);
    }
    std::shuffle(known.begin(), known.end(), rng_);
    std::vector<std::string> out;
    out.reserve(shuffled_.size());
    if (!first.empty()) out.push_back(first);
    std::uniform_real_distribution<double> jitter(0.0, 0.004);
    if (known.size() <= 24) {
        std::optional<double> cur;
        if (tempo.count(first)) cur = tempo[first];
        else if (!known.empty()) cur = tempo[known.front()];
        while (!known.empty()) {
            size_t best = 0;
            if (cur) {
                double bestD = 1e9;
                for (size_t k = 0; k < known.size(); k++) {
                    const double d = tempoDistance(tempo[known[k]], *cur) + jitter(rng_);
                    if (d < bestD) bestD = d, best = k;
                }
            }
            out.push_back(known[best]);
            cur = tempo[known[best]];
            known.erase(known.begin() + static_cast<std::ptrdiff_t>(best));
        }
    } else {
        const auto bin = [&](const std::string& k) { return static_cast<int>(std::floor(std::log(tempo[k] / 85.0) / std::log(1.04))); };
        std::map<int, std::vector<std::string>> bins;
        for (const auto& k : known) bins[bin(k)].push_back(k);
        int startBin = bins.begin()->first;
        if (tempo.count(first)) startBin = bin(first);
        else {
            auto it = bins.begin();
            std::advance(it, std::uniform_int_distribution<size_t>(0, bins.size() - 1)(rng_));
            startBin = it->first;
        }
        const int lo = bins.begin()->first, hi = bins.rbegin()->first;
        const auto half = [&](int b, bool firstHalf) {
            const auto it = bins.find(b);
            if (it == bins.end()) return;
            const size_t mid = (it->second.size() + 1) / 2;
            if (firstHalf) out.insert(out.end(), it->second.begin(), it->second.begin() + static_cast<std::ptrdiff_t>(mid));
            else out.insert(out.end(), it->second.begin() + static_cast<std::ptrdiff_t>(mid), it->second.end());
        };
        for (int b = startBin; b <= hi; b++) half(b, true);
        for (int b = hi; b >= lo; b--) half(b, false);
        for (int b = lo; b < startBin; b++) half(b, true);
    }
    std::shuffle(unknown.begin(), unknown.end(), rng_);
    out.insert(out.end(), unknown.begin(), unknown.end());
    shuffled_ = std::move(out);
}

void MusicQueue::set(std::vector<Json> songs, int start, bool shuffle) {
    entries_.clear();
    original_.clear();
    shuffled_.clear();
    current_.clear();
    for (auto& s : songs) {
        Entry e{newId(), std::move(s)};
        original_.push_back(e.id);
        entries_.emplace(e.id, std::move(e));
    }
    if (!original_.empty()) current_ = original_[static_cast<size_t>(std::clamp(start, 0, static_cast<int>(original_.size()) - 1))];
    shuffle_ = shuffle;
    if (shuffle_) reshuffle();
}

void MusicQueue::add(std::vector<Json> songs, bool next) {
    std::vector<std::string> ids;
    for (auto& s : songs) {
        Entry e{newId(), std::move(s)};
        ids.push_back(e.id);
        entries_.emplace(e.id, std::move(e));
    }
    if (ids.empty()) return;
    auto insert = [&](std::vector<std::string>& list) {
        auto at = list.end();
        if (next && !current_.empty()) {
            const auto cur = std::find(list.begin(), list.end(), current_);
            if (cur != list.end()) at = cur + 1;
        }
        list.insert(at, ids.begin(), ids.end());
    };
    insert(original_);
    if (shuffle_) insert(shuffled_);
    if (current_.empty()) current_ = (shuffle_ ? shuffled_ : original_).front();
}

bool MusicQueue::move(int from, int to) {
    auto& o = playOrder();
    const int n = static_cast<int>(o.size());
    if (from < 0 || from >= n || to < 0 || to >= n) return false;
    if (from == to) return true;
    const std::string id = o[static_cast<size_t>(from)];
    o.erase(o.begin() + from);
    o.insert(o.begin() + to, id);
    return true;
}

bool MusicQueue::remove(const std::string& entryId) {
    if (!entries_.count(entryId)) return false;
    if (entryId == current_) {
        // The next one becomes current (or the one before, at the end).
        const auto& o = playOrder();
        const int at = positionOf(entryId);
        std::string replacement;
        if (at + 1 < static_cast<int>(o.size()))
            replacement = o[static_cast<size_t>(at + 1)];
        else if (at > 0)
            replacement = o[static_cast<size_t>(at - 1)];
        current_ = replacement;
    }
    original_.erase(std::remove(original_.begin(), original_.end(), entryId), original_.end());
    shuffled_.erase(std::remove(shuffled_.begin(), shuffled_.end(), entryId), shuffled_.end());
    entries_.erase(entryId);
    return true;
}

void MusicQueue::clear() {
    entries_.clear();
    original_.clear();
    shuffled_.clear();
    current_.clear();
}

void MusicQueue::setShuffle(bool on) {
    if (on == shuffle_) return;
    shuffle_ = on;
    if (on)
        reshuffle();
    else
        shuffled_.clear();
}

void MusicQueue::setRepeat(Repeat repeat) { repeat_ = repeat; }

const MusicQueue::Entry* MusicQueue::current() const { return find(current_); }

int MusicQueue::currentIndex() const { return current_.empty() ? -1 : positionOf(current_); }

const MusicQueue::Entry* MusicQueue::find(const std::string& entryId) const {
    const auto it = entries_.find(entryId);
    return it == entries_.end() ? nullptr : &it->second;
}

bool MusicQueue::jump(const std::string& entryId) {
    if (!entries_.count(entryId)) return false;
    current_ = entryId;
    return true;
}

const MusicQueue::Entry* MusicQueue::peekNext() const {
    if (current_.empty()) return nullptr;
    if (repeat_ == Repeat::One) return current();
    const auto& o = playOrder();
    const int at = positionOf(current_);
    if (at >= 0 && at + 1 < static_cast<int>(o.size())) return find(o[static_cast<size_t>(at + 1)]);
    if (repeat_ == Repeat::All && !o.empty()) return find(o.front());
    return nullptr;
}

bool MusicQueue::advance() {
    const Entry* n = peekNext();
    if (!n) return false;
    current_ = n->id;
    return true;
}

bool MusicQueue::back() {
    if (current_.empty()) return false;
    const auto& o = playOrder();
    const int at = positionOf(current_);
    if (at > 0) {
        current_ = o[static_cast<size_t>(at - 1)];
        return true;
    }
    if (repeat_ == Repeat::All && !o.empty()) {
        current_ = o.back();
        return true;
    }
    return false;
}

std::vector<const MusicQueue::Entry*> MusicQueue::order() const {
    std::vector<const Entry*> out;
    for (const auto& id : playOrder())
        if (const Entry* e = find(id)) out.push_back(e);
    return out;
}

Json MusicQueue::toJson() const {
    Json list = Json::array();
    for (const Entry* e : order()) list.push_back(Json{{"entryId", e->id}, {"song", e->song}});
    return Json{{"entries", list},
                {"current", current_},
                {"index", currentIndex()},
                {"shuffle", shuffle_},
                {"repeat", repeatId(repeat_)}};
}

Json MusicQueue::save() const {
    Json entries = Json::array();
    for (const auto& id : original_) {
        const Entry* e = find(id);
        if (e) entries.push_back(Json{{"id", e->id}, {"song", e->song}});
    }
    return Json{{"entries", entries},
                {"shuffled", shuffled_},
                {"current", current_},
                {"shuffle", shuffle_},
                {"repeat", repeatId(repeat_)},
                {"nextId", nextId_}};
}

void MusicQueue::load(const Json& saved) {
    clear();
    if (!saved.is_object()) return;
    try {
        for (const auto& e : saved.value("entries", Json::array())) {
            Entry entry{e.value("id", std::string()), e.value("song", Json::object())};
            if (entry.id.empty() || entries_.count(entry.id)) continue;
            original_.push_back(entry.id);
            entries_.emplace(entry.id, std::move(entry));
        }
        for (const auto& id : saved.value("shuffled", Json::array()))
            if (id.is_string() && entries_.count(id.get<std::string>())) shuffled_.push_back(id.get<std::string>());
        current_ = saved.value("current", std::string());
        if (!entries_.count(current_)) current_ = original_.empty() ? std::string() : original_.front();
        shuffle_ = saved.value("shuffle", false);
        // A shuffled order that lost entries (or never had them) is made again.
        if (shuffle_ && shuffled_.size() != original_.size()) reshuffle();
        repeat_ = repeatFromId(saved.value("repeat", std::string("off"))).value_or(Repeat::Off);
        nextId_ = std::max<uint64_t>(saved.value("nextId", uint64_t{1}), original_.size() + 1);
    } catch (const std::exception&) {
        clear();
    }
}

} // namespace finstack
