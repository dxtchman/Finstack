// A song's colours from its cover, for the now-playing screen (music.palette).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace finstack::palette {

// From the cover's pixels (0xAARRGGBB, a small copy of it is plenty): two or three "#rrggbb" colours, the main
// one first, bright enough for the dark player. Empty when there's nothing to go on.
std::vector<std::string> pick(const std::vector<uint32_t>& argb);

// The song's colours for the player's waveform, the ring round the cover and the play button's ring, as Sonicwave
// makes them (SongGradient): three "#rrggbb" that sweep smoothly from one to the next round the colour wheel, bright
// enough to glow on the dark player. A grey cover gets a metallic sheen from its warmth or coolness, a black-and-white
// one a silvery cool-to-warm one. Always three.
std::vector<std::string> song(const std::vector<uint32_t>& argb);

} // namespace finstack::palette
