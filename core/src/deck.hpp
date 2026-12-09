// The DJ Deck (dj.deck.*): two decks and a mixer played by hand, as in Sonicwave. The sound is the Sonica engine's
// (sonica::deck::Mixer); this is the rest: songs loading onto the decks, taking over the music player's output while
// a deck plays, the headphones output for cueing, cue points kept with each song, the song list (Sets, the DJ list,
// all songs), the computer keyboard, and DJ controllers (MIDI, the messages handed over by each app).
#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "firefin/json.hpp"
#include "mixes.hpp"
#include "sonica/deck.hpp"

namespace sonica {
class Decoder;
class FloatRing;
}

namespace firefin {

// ---------------------------------------------------------------------------------------------------- controls

namespace deck_controls {

/** What a control is called on screen ("Deck A: Play / pause"), for Learn and the controller monitor. */
std::string label(const std::string& id);
/** 0 for "A.…", 1 for "B.…", -1 for the mixer's and the song list's. */
int deckOf(const std::string& id);

/** The computer keyboard, laid out like Mixxx's keyboard mapping: left hand deck A, right hand deck B. key: a
 *  lowercase letter or digit, ";", ",", ".", "/", "f1".."f12", "space", "enter". */
std::string keyControl(const std::string& key, bool shift);
/** What's printed on the buttons: control → key ("A.play" → "D"). */
Json keyHints();
/** The help card: [[keys, what], ...]. */
Json keyHelp();

/** One controller message: a note (button or pad) or a control change (fader, knob, jog). */
struct MidiKey {
    bool cc = false;
    int ch = 0;
    int num = 0;
    std::string code() const;  // "n:0:11", "c:6:31"
    std::string text() const;  // "Note 0B ch 1"
    static std::optional<MidiKey> parse(const std::string& code);
    bool operator<(const MidiKey& o) const { return std::tie(cc, ch, num) < std::tie(o.cc, o.ch, o.num); }
    bool operator==(const MidiKey& o) const { return cc == o.cc && ch == o.ch && num == o.num; }
};

/** How a controller's messages map to controls. inverted: controls whose value runs the other way (Pioneer's
 *  tempo faders). */
struct MidiMap {
    std::string name = "None";
    std::map<MidiKey, std::string> bindings;
    std::set<std::string> inverted;
    int jogPerRev = 720;
    Json toJson() const;
    static MidiMap fromJson(const Json& j);
    /** Pioneer DDJ-400 and DDJ-FLX4 (they send the same messages). */
    static const MidiMap& pioneer400();
    /** A built-in mapping for a controller by its name, if there is one. */
    static const MidiMap* forDevice(const std::string& name);
};

} // namespace deck_controls

// ------------------------------------------------------------------------------------------------------- sets

namespace deck_sets {

/** A style of set: its id, name, the genres it takes (and leaves out), its tempo range, how it's mixed, and settings
 *  to match (a sharp crossfader, a loop length in beats). */
struct Style {
    std::string id, name;
    std::vector<std::string> words, notWords;
    double lo = 0, hi = 0;
    std::string tip;
    bool sharp = false;
    double loop = 16;
};
const std::vector<Style>& styles();
const Style* style(const std::string& id);

struct Pick {
    std::string id;
    double bpm = 0;
    double energy = 0;
};
/** The songs that fit a style (measured tempo within its range, half and double time counted, 2–10 minutes). */
std::vector<Pick> candidates(const Style& s, const std::vector<mixes::Song>& songs);
/** A set of about size songs: no more than two per artist, favourites and songs played a lot more likely, in an order
 *  that builds (warm-up, build, peak, closer). Another seed, another set. */
std::vector<Pick> build(const Style& s, const std::vector<mixes::Song>& songs, int seed, int size = 18);

} // namespace deck_sets

// -------------------------------------------------------------------------------------------------------- deck

class DjDeck {
public:
    struct Host {
        /** Opens a song to read from the start (blocking). */
        std::function<std::unique_ptr<sonica::Decoder>(const Json& song, std::string* error)> open;
        /** The music player's output: given the deck's mix, or back to the songs with nullptr. */
        std::function<void(std::function<void(float*, int, int)>)> takeOutput;
        std::function<void()> pauseMusic;
        /** What the output is ("Built-in speakers"), for the top of the deck. */
        std::function<std::string()> outputName;
        /** The analyzer's beat: {beat ms, first beat ms}, nothing when unmeasured. */
        std::function<std::optional<std::pair<double, double>>(const std::string& accountId, const std::string& id)> beat;
        std::function<Json(const std::string& key, const Json& fallback)> getSetting;
        std::function<void(const std::string& key, const Json& value)> setSetting;
        std::function<void(const std::string& type, const Json& data)> emit;
        /** Songs for the song list: the library's songs (start, limit, search), every song for the sets, songs by id. */
        std::function<Json(const std::string& accountId, const Json& p)> songs;
        std::function<void(const std::string& accountId, std::vector<mixes::Song>& out)> allSongs;
        std::function<Json(const std::string& accountId, const std::vector<std::string>& ids)> songsById;
        /** A computer (keyboard hints, the headphones output) rather than a phone. */
        bool computer = false;
    };

    explicit DjDeck(Host host);
    ~DjDeck();
    DjDeck(const DjDeck&) = delete;
    DjDeck& operator=(const DjDeck&) = delete;

    /** The deck screen opened (accountId: whose songs the list shows) or closed: closing stops both decks and gives
     *  the output back to the music player. */
    Json open(const std::string& accountId);
    void close();
    /** The music player wants its output back (play pressed there): the decks stop. */
    void release();

    Json state();
    /** "Send to DJ Deck": onto the DJ list, and straight onto a deck that has nothing on it. */
    Json send(const std::string& accountId, const std::vector<Json>& songs);
    /** Loads a song on deck i. */
    Json load(int i, const Json& song);

    /** A button pressed or let go, by name ("A.play", "B.hot3", "mix.quantize"). */
    void press(const std::string& id, bool down);
    /** A fader or knob set, in its own units: tempo, EQ, filter and crossfader -1..1, trim in dB, faders and the
     *  master 0..1, seek 0..1 of the song. */
    void set(const std::string& id, double value);
    /** A jog wheel (or the platter, or the waveform) turned by revolutions. */
    void jog(int i, double revolutions);
    /** A key on the computer keyboard. {handled, help}. */
    Json key(const std::string& key, bool down, bool shift);

    /** The song list. */
    Json browse(const Json& p);
    /** Sets: the shown style's settings (crossfader curve, loop length); its songs onto the DJ list. */
    Json useSetSettings();
    Json queueSet();

    /** Deck i's waveform from point from on, for the screens to draw. */
    Json wave(int i, int from);

    /** Controllers. */
    void midiDevices(const std::vector<std::string>& names);
    void midi(const std::vector<std::array<int, 3>>& messages);
    Json learn(bool on, const std::string& target, bool hasTarget);
    void usePreset(const std::string& name);
    /** Outputs for the headphones, and the one chosen. */
    Json outputs();
    void setCueDevice(const std::string& id);

private:
    struct Slot {
        Json song;  // what's loaded (null when nothing)
        std::string error;
        std::shared_ptr<std::atomic<bool>> cancel;
    };
    struct Loader {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> done;
    };
    struct CueOutput;

    void after();  // after every command: take the output over when a deck sounds, keep cue points, lights
    void loadLocked(int i, const Json& song);
    Json takeLights();
    void sendLights(const Json& messages);  // outside the lock: the app may call back in
    void say(const std::string& text);
    void loadThread(int i, std::shared_ptr<sonica::deck::Track> t, Json song, std::shared_ptr<std::atomic<bool>> cancel);
    void saveCues(int i);
    void controlPress(const std::string& id, bool down);
    void controlValue(const std::string& id, float v, bool inverted);
    void controlStep(const std::string& id, int steps, int perRev);
    void loadSelected(int deck);  // -1: a deck that's empty or stopped
    void moveSelected(int steps);
    void lights();
    void midiLog(const std::string& s);
    void openCue();
    void closeCue();
    Json browseLocked();
    void refreshSets(const std::string& accountId);

    Host host_;
    sonica::deck::Mixer mixer_;
    std::mutex m_;
    bool open_ = false;
    bool taken_ = false;
    std::string accountId_;
    std::array<Slot, 2> slots_;
    std::vector<Loader> loaders_;
    std::string message_;
    int messageId_ = 0;
    std::string outputLabel_;
    std::set<std::string> heldKeys_;
    bool shift_ = false;
    int glide_ = 0;

    // The song list.
    std::vector<Json> djList_;
    int tab_ = 0;  // 0 sets, 1 the DJ list, 2 all songs
    std::string query_;
    std::string style_;
    int seed_ = 0;
    int selected_ = 0;
    std::vector<Json> items_;
    std::vector<long> itemBpm_;
    std::vector<deck_sets::Pick> picks_;
    std::vector<std::pair<std::string, int>> styleCounts_;
    std::string setsAccount_;
    std::vector<mixes::Song> setSongs_;
    std::chrono::steady_clock::time_point setsAt_{};
    int listVersion_ = 0;
    int builtVersion_ = -1;

    // Controllers.
    deck_controls::MidiMap map_;
    bool customMap_ = false;
    std::vector<std::string> devices_;
    bool learning_ = false;
    std::string learnTarget_;
    std::deque<std::string> monitor_;
    std::map<deck_controls::MidiKey, int> msb_;
    std::map<deck_controls::MidiKey, bool> lit_;
    std::vector<Json> pendingLights_;

    // The headphones.
    std::string cueDevice_;
    std::unique_ptr<CueOutput> cueOut_;
    std::unique_ptr<sonica::FloatRing> cueRing_;
    std::vector<float> cueBuf_;
    std::atomic<bool> cueOn_{false};
};

} // namespace firefin
