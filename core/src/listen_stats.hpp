// Stats from the listening log (music.stats): listening time, plays, the top songs, artists, albums and genres,
// when you listen, streaks and the like, for a week, a month, this year or all time, as Sonica's Stats and
// Wrapped have them.
#pragma once

#include <climits>
#include <string>
#include <unordered_map>

#include "finstack/json.hpp"
#include "mixes.hpp"

namespace finstack::stats {

// period: "week" (the last 7 days), "month" (the last 30), "year" (this calendar year) or "all". nowSec: now.
// utcOffsetMin: local time as minutes from UTC, or INT_MIN for the device's own time zone. deviceNames: the other
// devices' names by id. Pictures of the top songs and albums are the caller's to fill ("image" is left empty).
Json compute(const mixes::Inputs& in, const std::string& period, long long nowSec, int utcOffsetMin,
             const std::unordered_map<std::string, std::string>& deviceNames);

} // namespace finstack::stats
