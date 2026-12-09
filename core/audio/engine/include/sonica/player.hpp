// The music player: one song after another, gapless when they follow on (same rate and channels: the decoder is
// swapped inside the same chain, so not a sample is lost between album tracks), or blended over two lanes when a
// crossfade or Automix plan says so. Each song goes through its own sound chain (EQ, leveling, the rest) and the
// shared resampler, then the volume, then the sound card.
//
// Threads: each song decodes ahead on its own thread (a song read over the network may stall without the sound
// stopping); one mixer thread builds the sound into a small ring that the sound card's callback empties without
// ever waiting. What the speakers are playing (the song, its position) is worked out from what the card has taken,
// so the position and the "next song started" event follow the sound, not the decoding.
//
// Translated from desktop/src/main/kotlin/com/andy/jellywave/desktop/DesktopEngine.kt (its mixer and lanes).
// Speed and pitch are a time stretch (dsp/stretch.hpp) and the resampler; skipping silence leaves out the rest of a
// long quiet stretch. A beat-matched blend brings the new song in at the old one's tempo (the plan's ratio), exactly
// on the old one's beat (even when the mixer reaches the switch a moment late), and eases it back to its own tempo
// over the 8 seconds after. Not here yet: the DJ's voice.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "sonica/automix.hpp"
#include "sonica/decoder.hpp"
#include "sonica/dsp/sound_settings.hpp"

namespace sonica {

/** A song for the player. */
struct PlayerItem {
    /** The app's name for this entry (a queue entry's id): events say which song they're about. */
    std::string key;
    /** Opens the song at startMs. Called on the song's own loading thread; may block (it reads the network). */
    std::function<std::unique_ptr<Decoder>(int64_t startMs, std::string* error)> open;
    /** The length from the library, until the decoder knows better. */
    int64_t durationMs = 0;
    /** The server's ReplayGain for the song, in dB; without it the file's own tag is used. */
    std::optional<float> gainDb;
};

struct PlayerEvent {
    enum class Type {
        /** The speakers moved on to the song with this key (gapless, after a blend, or after the last ended). */
        Advanced,
        /** The last song finished: nothing more to play. */
        Ended,
        /** The song with this key couldn't be played (message says why); the player went on to the next. */
        Error,
    };
    Type type = Type::Advanced;
    std::string key;
    std::string message;
};

/** A blend in progress, for the player screen. */
struct BlendState {
    std::string fromKey;
    std::string toKey;
    float progress = 0;
    std::string style;
    bool beatMatched = false;
    int64_t fadeMs = 0;
    /** An Automix blend (false: the crossfade setting's). */
    bool automix = false;
    /** Beat-matched: the old song's beat length (ms), and the new song's tempo against its own at the start. */
    float beatMs = 0;
    float ratio = 1;
};

/** What's playing, as the speakers have it. */
struct PlayerStatus {
    std::string key;
    int64_t positionMs = 0;
    int64_t durationMs = 0;
    bool playing = false;
    /** Waiting for the song's first sound (opening it, or a stalled stream). */
    bool buffering = false;
    std::optional<BlendState> blend;
    /** The real format of the song playing ("FLAC 24-bit 96 kHz"). */
    std::string format;
    /** How it reaches the speakers ("FLAC 16-bit 44.1 kHz → resampled to 48 kHz"). */
    std::string output;
};

class Player {
public:
    struct Config {
        /** The output's rate; 0 = each song's own (the output reopens when a song that doesn't follow on needs
         *  another rate). */
        int outputRate = 0;
        /** From AudioOutput::devices(); empty = the system default. */
        std::string deviceId;
        /** How much finished sound waits for the card: more rides out a busy phone, less reacts faster. */
        int bufferMs = 200;
        /** Testing: miniaudio's null device (no sound card needed, the clock still runs). */
        bool nullBackend = false;
        /** Testing: no sound card at all; pull() takes the sound instead, as fast as it's made. */
        bool manual = false;
        /** With manual: the rate pull() delivers at (0 = each song's own). */
        int manualRate = 0;
    };

    using Listener = std::function<void(const PlayerEvent&)>;

    explicit Player(const Config& config);
    ~Player();
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    /** Called on the player's own thread, never while it holds its lock (so the listener may call back in). */
    void setListener(Listener listener);

    /** Starts item at startMs, dropping whatever played before (and the next song). */
    void play(PlayerItem item, int64_t startMs, bool autoPlay = true);
    /** The song after this one (nothing = stop after it), and how to get there (nothing = back to back). */
    void setNext(std::optional<PlayerItem> item, std::optional<automix::Plan> plan = std::nullopt);
    void pause();
    void resume();
    /** Jumps within the song playing. Seeking during a blend ends it on the new song. */
    void seek(int64_t ms);
    void stop();
    /** 0..1, glided so nothing clicks (heard as volume²). */
    void setVolume(float volume);
    /** The sound chain's settings, for every song from the next block on. */
    void setSound(const SoundSettings& sound);
    /** Speed (0.5..3, the song's time per real time) and pitch (0.5..2, 1 = as recorded) set apart, and skipping
     *  long silences; for every song from the next block on. Speed 1 and pitch 1 leave the sound untouched. */
    void setPlayback(float speed, float pitch, bool skipSilence);
    /** Sing mode: how loud the vocals in the middle of the mix stay, 0 (gone) to 1 (untouched). */
    void setVocals(float level);
    /** Cuts a blend short: the new song plays on its own. */
    void endBlend();

    /** Fills frames frames of stereo at rate (the output's): another source of sound, such as the DJ Deck. */
    using External = std::function<void(float* out, int frames, int rate)>;
    /** Hands the output to another source (the songs stay where they are, paused by the caller), or back to the
     *  songs with nullptr. What was waiting for the card is dropped either way, and the external source is kept
     *  only a few blocks ahead of the card so it reacts quickly. */
    void setExternal(External render);

    PlayerStatus status() const;
    bool isPlaying() const;
    int64_t positionMs() const;
    /** The visualizer: how loud each of `bands` pitch bands (40 Hz to 16 kHz) is in what the speakers are playing
     *  now, 0..1. All zero while paused. */
    std::vector<float> spectrum(int bands) const;
    /** The visualizer levels as the Sonica phone app reads them: `bands` pitch bands from 45 Hz to 10 kHz, each the
     *  loudest part of it in dB mapped from -52..-6 dB to 0..1 (not scaled to the moment, so quiet music stays low).
     *  Half-rate sound, 1024 points. All zero while paused. */
    std::vector<float> levels(int bands) const;
    /** The output's sample rate (0 while none is open). */
    int outputRate() const;

    /** With Config::manual: takes up to frames frames of the finished stereo sound, as a sound card would.
     *  Returns how many there were (0 when nothing is ready yet). */
    int pull(float* out, int frames);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace sonica
