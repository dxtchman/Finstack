// The sound chain's settings from the music settings' JSON ("sound"), for the player and for drawing the curve.
#pragma once

#include "firefin/json.hpp"
#include "sonica/dsp/sound_settings.hpp"

namespace firefin {

// eq {on, bands (10, 15 or 31 gains in dB), preamp, bass, treble}, preventClipping, correction {on, name, source,
// preamp, filters}, mono, balance, width, crossfeed.
sonica::SoundSettings soundFrom(const Json& sound);

} // namespace firefin
