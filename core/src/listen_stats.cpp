// Stats from the listening log, as Sonica's Stats and Wrapped work them out (ListenStats), with the listening time
// the log keeps for every song heard.
#include "listen_stats.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <functional>
#include <map>
#include <set>
#include <vector>

#include "genre_families.hpp"

namespace finstack::stats {
namespace {

const char* kWeekShort[] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
const char* kWeekLong[] = {"Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"};
const char* kMonthShort[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
const char* kMonthLong[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September",
                            "October", "November", "December"};

// Days from 1970-01-01 (Howard Hinnant's days_from_civil) and back.
long long daysFromCivil(int y, int m, int d) {
    y -= m <= 2;
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = static_cast<unsigned>((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<long long>(doe) - 719468;
}

struct Civil {
    int y, m, d;
};

Civil civilFromDays(long long z) {
    z += 719468;
    const long long era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int y = static_cast<int>(yoe) + static_cast<int>(era * 400);
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned d = doy - (153 * mp + 2) / 5 + 1;
    const unsigned m = mp < 10 ? mp + 3 : mp - 9;
    return {y + (m <= 2), static_cast<int>(m), static_cast<int>(d)};
}

// Monday = 0.
int weekdayOfDay(long long day) { return static_cast<int>(((day + 3) % 7 + 7) % 7); }

// Local time: a fixed offset (tests) or the device's time zone.
struct Local {
    int offsetMin = INT_MIN;

    std::tm at(long long t) const {
        std::tm tm{};
        std::time_t x = static_cast<std::time_t>(offsetMin == INT_MIN ? t : t + offsetMin * 60LL);
#if defined(_WIN32)
        offsetMin == INT_MIN ? localtime_s(&tm, &x) : gmtime_s(&tm, &x);
#else
        offsetMin == INT_MIN ? localtime_r(&x, &tm) : gmtime_r(&x, &tm);
#endif
        return tm;
    }
    long long day(long long t) const {
        const std::tm tm = at(t);
        return daysFromCivil(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    }
    // When a local date starts.
    long long start(int y, int m, int d) const {
        if (offsetMin != INT_MIN) return daysFromCivil(y, m, d) * 86400 - offsetMin * 60LL;
        std::tm tm{};
        tm.tm_year = y - 1900;
        tm.tm_mon = m - 1;
        tm.tm_mday = d;
        tm.tm_isdst = -1;
        return static_cast<long long>(std::mktime(&tm));
    }
};

struct Tally {
    int plays = 0;
    double ms = 0;
    std::string name, sub, id, extra;
};

Json ranked(std::map<std::string, Tally>& by, size_t n, const std::function<Json(const std::string&, const Tally&)>& toJson) {
    std::vector<std::pair<std::string, const Tally*>> v;
    for (const auto& [k, t] : by)
        if (t.plays > 0) v.emplace_back(k, &t);
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) {
        if (a.second->plays != b.second->plays) return a.second->plays > b.second->plays;
        if (a.second->ms != b.second->ms) return a.second->ms > b.second->ms;
        return a.first < b.first;
    });
    Json out = Json::array();
    for (size_t i = 0; i < v.size() && i < n; i++) out.push_back(toJson(v[i].first, *v[i].second));
    return out;
}

int minutesOf(double ms) { return static_cast<int>(std::lround(ms / 60000.0)); }

} // namespace

Json compute(const mixes::Inputs& in, const std::string& period, long long nowSec, int utcOffsetMin,
             const std::unordered_map<std::string, std::string>& deviceNames) {
    const Local local{utcOffsetMin};
    const std::tm nowTm = local.at(nowSec);
    const int year = nowTm.tm_year + 1900;
    const long long today = local.day(nowSec);

    // The period, and the one before it to compare with.
    long long from = 0, to = nowSec + 1, prevFrom = 0, prevTo = 0;
    std::string label = "All time", id = "all";
    if (period == "week" || period == "month") {
        const int days = period == "week" ? 7 : 30;
        from = nowSec - days * 86400LL;
        prevFrom = from - days * 86400LL, prevTo = from;
        label = period == "week" ? "Last 7 days" : "Last 30 days";
        id = period;
    } else if (period == "year") {
        from = local.start(year, 1, 1);
        prevFrom = local.start(year - 1, 1, 1), prevTo = prevFrom + (nowSec - from);
        label = std::to_string(year);
        id = "year";
    }

    std::unordered_map<std::string, const mixes::Song*> byId;
    for (const auto& s : in.songs) byId[s.id] = &s;

    double totalMs = 0, prevMs = 0;
    int plays = 0, skips = 0;
    std::map<std::string, Tally> songs, artists, albums, genres, devices;
    std::vector<double> byHour(24, 0), byWeekday(7, 0);
    std::vector<int> playsByHour(24, 0), playsByWeekday(7, 0);
    std::map<long long, double> byDay;
    std::set<std::string> before;
    bool anyBefore = false;
    const mixes::Listen* first = nullptr;
    for (const auto& l : in.listens) {
        const mixes::Song* s = nullptr;
        if (auto it = byId.find(l.songId); it != byId.end()) s = it->second;
        if (l.at < from) {
            anyBefore = true;
            if (s) before.insert(s->artistKey);
            if (l.at >= prevFrom && l.at < prevTo) prevMs += static_cast<double>(std::max<int64_t>(0, l.playedMs));
            continue;
        }
        if (l.at >= to) continue;
        const double ms = static_cast<double>(std::max<int64_t>(0, l.playedMs));
        totalMs += ms;
        const int played = l.skipped ? 0 : 1;
        plays += played;
        skips += l.skipped ? 1 : 0;
        if (!first && !l.skipped) first = &l;
        const std::tm tm = local.at(l.at);
        const int wd = (tm.tm_wday + 6) % 7;
        byHour[static_cast<size_t>(tm.tm_hour)] += ms;
        byWeekday[static_cast<size_t>(wd)] += ms;
        playsByHour[static_cast<size_t>(tm.tm_hour)] += played;
        playsByWeekday[static_cast<size_t>(wd)] += played;
        byDay[daysFromCivil(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday)] += ms;
        Tally& d = devices[l.device];
        d.plays += played, d.ms += ms;
        if (!s) continue;
        Tally& song = songs[s->id];
        song.plays += played, song.ms += ms, song.name = s->name, song.sub = s->artist, song.extra = s->albumId;
        Tally& artist = artists[s->artistKey];
        artist.plays += played, artist.ms += ms;
        if (artist.name.empty()) artist.name = s->artist;
        if (!s->albumId.empty()) {
            Tally& album = albums[s->albumId];
            album.plays += played, album.ms += ms, album.name = s->album, album.sub = s->artist;
        }
        if (!s->families.empty()) {
            Tally& g = genres[s->families.front()];
            g.plays += played, g.ms += ms;
        }
    }

    Json out{{"period", id}, {"label", label}, {"from", from}, {"to", to}};
    out["minutes"] = minutesOf(totalMs);
    out["plays"] = plays;
    out["skips"] = skips;
    int songCount = 0, artistCount = 0, albumCount = 0, newArtists = 0;
    for (const auto& [k, t] : songs) songCount += t.plays > 0;
    for (const auto& [k, t] : albums) albumCount += t.plays > 0;
    for (const auto& [k, t] : artists)
        if (t.plays > 0) {
            artistCount++;
            if (anyBefore && !before.count(k)) newArtists++;
        }
    out["songs"] = songCount;
    out["artists"] = artistCount;
    out["albums"] = albumCount;
    out["newArtists"] = newArtists;
    out["change"] = prevMs > 0 && id != "all" ? Json(static_cast<int>(std::lround((totalMs - prevMs) / prevMs * 100))) : Json();

    out["topSongs"] = ranked(songs, 10, [](const std::string& k, const Tally& t) {
        return Json{{"id", k}, {"name", t.name}, {"artist", t.sub}, {"albumId", t.extra}, {"image", ""},
                    {"plays", t.plays}, {"minutes", minutesOf(t.ms)}};
    });
    out["topArtists"] = ranked(artists, 10, [&](const std::string& k, const Tally& t) {
        Json j{{"name", t.name}, {"id", ""}, {"image", ""}, {"plays", t.plays}, {"minutes", minutesOf(t.ms)}};
        if (auto it = in.artistIds.find(k); it != in.artistIds.end()) j["id"] = it->second.first, j["image"] = it->second.second;
        return j;
    });
    out["topAlbums"] = ranked(albums, 10, [](const std::string& k, const Tally& t) {
        return Json{{"id", k}, {"name", t.name}, {"artist", t.sub}, {"image", ""}, {"plays", t.plays}, {"minutes", minutesOf(t.ms)}};
    });
    out["topGenres"] = ranked(genres, 8, [&](const std::string& k, const Tally& t) {
        const auto* f = finstack::genres::family(k);
        Json j{{"id", k}, {"name", f ? f->name : k}, {"plays", t.plays}, {"minutes", minutesOf(t.ms)},
               {"share", totalMs > 0 ? t.ms / totalMs : 0.0}};
        if (f) j["c1"] = finstack::genres::colour(f->c1), j["c2"] = finstack::genres::colour(f->c2);
        return j;
    });

    Json hours = Json::array(), weekdays = Json::array();
    for (double ms : byHour) hours.push_back(minutesOf(ms));
    for (double ms : byWeekday) weekdays.push_back(minutesOf(ms));
    out["byHour"] = hours;
    out["byWeekday"] = weekdays;

    // Over time: the days of a week or month, the months of the year, or the years.
    Json timeline = Json::array();
    if (id == "week" || id == "month") {
        const int days = id == "week" ? 7 : 30;
        for (long long d = today - days + 1; d <= today; d++) {
            const Civil c = civilFromDays(d);
            const std::string name = id == "week" ? std::string(kWeekShort[weekdayOfDay(d)])
                                                  : std::string(kMonthShort[c.m - 1]) + " " + std::to_string(c.d);
            const auto it = byDay.find(d);
            timeline.push_back(Json{{"label", name}, {"minutes", minutesOf(it == byDay.end() ? 0 : it->second)}});
        }
    } else if (id == "year") {
        std::vector<double> months(12, 0);
        for (const auto& [d, ms] : byDay) {
            const Civil c = civilFromDays(d);
            if (c.y == year) months[static_cast<size_t>(c.m - 1)] += ms;
        }
        for (int m = 0; m < 12; m++) timeline.push_back(Json{{"label", kMonthShort[m]}, {"minutes", minutesOf(months[static_cast<size_t>(m)])}});
    } else if (!byDay.empty()) {
        std::map<int, double> years;
        for (const auto& [d, ms] : byDay) years[civilFromDays(d).y] += ms;
        for (int y = years.begin()->first; y <= year; y++)
            timeline.push_back(Json{{"label", std::to_string(y)}, {"minutes", minutesOf(years.count(y) ? years[y] : 0)}});
    }
    out["timeline"] = timeline;

    const auto peak = [](const std::vector<int>& v) {
        int best = -1, n = 0;
        for (size_t i = 0; i < v.size(); i++)
            if (v[i] > n) best = static_cast<int>(i), n = v[i];
        return best;
    };
    out["peakHour"] = peak(playsByHour);
    out["peakWeekday"] = peak(playsByWeekday);

    // The biggest day, and days in a row with music (the current run counts until today, or yesterday when nothing
    // has played yet today).
    out["busiestDay"] = Json();
    long long busiest = 0;
    double busiestMs = 0;
    for (const auto& [d, ms] : byDay)
        if (ms > busiestMs) busiest = d, busiestMs = ms;
    if (busiestMs > 0) {
        const Civil c = civilFromDays(busiest);
        char date[16];
        std::snprintf(date, sizeof date, "%04d-%02d-%02d", c.y, c.m, c.d);
        out["busiestDay"] = Json{{"date", date},
                                 {"label", std::string(kWeekLong[weekdayOfDay(busiest)]) + ", " + kMonthLong[c.m - 1] + " " +
                                               std::to_string(c.d) + (c.y != year ? ", " + std::to_string(c.y) : "")},
                                 {"minutes", minutesOf(busiestMs)}};
    }
    int longest = 0, run = 0;
    long long prev = 0;
    bool any = false;
    for (const auto& [d, ms] : byDay) {
        run = any && d == prev + 1 ? run + 1 : 1;
        longest = std::max(longest, run);
        prev = d, any = true;
    }
    int current = 0;
    for (long long d = byDay.count(today) ? today : today - 1; byDay.count(d); d--) current++;
    out["streak"] = Json{{"current", current}, {"longest", longest}};

    // A label for how you listen, like Wrapped's listening personality.
    {
        std::string name = "Just getting started", line = "Keep listening and your personality will show";
        if (plays >= 10) {
            const double total = plays;
            int night = 0, morning = 0;
            for (int h : {22, 23, 0, 1, 2, 3, 4}) night += playsByHour[static_cast<size_t>(h)];
            for (int h = 5; h <= 9; h++) morning += playsByHour[static_cast<size_t>(h)];
            const double weekend = (playsByWeekday[5] + playsByWeekday[6]) / total;
            const Json& topSongs = out["topSongs"];
            const Json& topArtists = out["topArtists"];
            const int topSong = topSongs.empty() ? 0 : topSongs[0]["plays"].get<int>();
            const int topArtist = topArtists.empty() ? 0 : topArtists[0]["plays"].get<int>();
            if (topSong >= 30 && topSong / total >= 0.03)
                name = "The Repeater", line = "Once you love a song, you really love it";
            else if (topArtist / total >= 0.2)
                name = "The Loyalist", line = topArtists[0]["name"].get<std::string>() + " can count on you";
            else if (night / total >= 0.35)
                name = "The Night Owl", line = "Your music comes alive after dark";
            else if (morning / total >= 0.3)
                name = "The Early Bird", line = "You start the day with a soundtrack";
            else if (artistCount > 0 && anyBefore && newArtists * 10 >= artistCount * 4)
                name = "The Explorer", line = "Always after new sounds: " + std::to_string(newArtists) + " new artists";
            else if (weekend >= 0.45)
                name = "The Weekender", line = "Saturdays and Sundays are for music";
            else if (artistCount >= 200)
                name = "The Collector", line = std::to_string(artistCount) + " artists and counting";
            else
                name = "The All-Rounder", line = "A bit of everything, all day long";
        }
        out["personality"] = Json{{"name", name}, {"line", line}};
    }

    out["firstListen"] = Json();
    if (first) {
        Json f{{"at", first->at}, {"id", first->songId}, {"name", ""}, {"artist", ""}};
        if (auto it = byId.find(first->songId); it != byId.end()) f["name"] = it->second->name, f["artist"] = it->second->artist;
        out["firstListen"] = f;
    }

    std::vector<std::pair<std::string, const Tally*>> devs;
    for (const auto& [k, t] : devices) devs.emplace_back(k, &t);
    std::sort(devs.begin(), devs.end(), [](const auto& a, const auto& b) { return a.second->ms > b.second->ms; });
    Json devOut = Json::array();
    for (const auto& [k, t] : devs) {
        const auto it = deviceNames.find(k);
        devOut.push_back(Json{{"name", k.empty() ? "This device" : it != deviceNames.end() ? it->second : "Another device"},
                              {"plays", t->plays}, {"minutes", minutesOf(t->ms)}});
    }
    out["devices"] = devOut;
    return out;
}

} // namespace finstack::stats
