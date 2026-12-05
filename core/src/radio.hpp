// Internet radio from the radio-browser.info directory (free and open, run by volunteers), as the Sonica app has
// it: search, popular stations, favourites kept on the phone.
#pragma once

#include <string>

#include "finstack/http.hpp"
#include "finstack/json.hpp"

namespace finstack::radio {

// Stations matching name (or the most listened to when empty), at most limit, as songs the player can queue:
// {id: "radio:<uuid>", name, albumArtist (country and tags), images.primary (its logo), streamUrl, radio: true,
// codec, bitrate}. Stations that only stream HLS are left out (the player reads plain streams).
Json search(HttpTransport& http, const std::string& name, int limit);

// A directory entry as a station song.
Json stationSong(const Json& entry);

} // namespace finstack::radio
