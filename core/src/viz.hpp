// The music, read once for everything on Now playing that moves with it (the waveform, the ring round the cover, the
// play button's ring), as Sonicwave's player reads it (LiveViz).
#pragma once

#include <array>
#include <vector>

namespace finstack::viz {

// Levels that lean on what changes (a beat, a drop) more than on how loud it is overall, so loud, heavily mastered
// songs still pulse instead of sitting at full.
class Live {
public:
    static constexpr int kBands = 24;
    // spectrum: the player's levels (Player::levels, any number of bands, low to high); moving: the song is playing
    // (when not, everything falls back to rest). dtMs: how long since the last reading; Sonicwave read every 33 ms.
    void update(const std::vector<float>& spectrum, bool moving, double dtMs);
    const std::array<float, kBands>& levels() const { return levels_; }
    float bass() const { return (levels_[0] + levels_[1] + levels_[2]) / 3.f; }
    float energy() const;
    // Everything at rest: nothing more to draw until the music plays again.
    bool still() const;

private:
    std::array<float, kBands> levels_{}, avg_{}, raw_{};
};

// A waveform scaled to the song itself: 14% of the height at its quietest, 60% at its loudest (so loud songs don't
// fill the whole height, and every song keeps headroom for the pulse).
std::vector<double> shape(const std::vector<double>& wave);

} // namespace finstack::viz
