// A song's colours from its cover, for the now-playing screen (music.palette).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace finstack::palette {

// From the cover's pixels (0xAARRGGBB, a small copy of it is plenty): two or three "#rrggbb" colours, the main
// one first, bright enough for the dark player. Empty when there's nothing to go on.
std::vector<std::string> pick(const std::vector<uint32_t>& argb);

} // namespace finstack::palette
