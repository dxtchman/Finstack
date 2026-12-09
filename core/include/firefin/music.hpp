#pragma once

// Music: the libraries copied into the database (so browsing is instant and works offline), the play queue, and
// the player that plays it through the Sonica engine and tells the server what was played.
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "firefin/connector.hpp"
#include "firefin/database.hpp"
#include "firefin/json.hpp"
#include "firefin/playback.hpp"
#include "firefin/stream.hpp"

namespace sonica {
class Decoder;
}

namespace firefin {
namespace taste_picker { struct Song; }

// What a song needs to be listed, queued and played: the item JSON, trimmed.
Json songJson(const MediaItem& song);

// ---------------------------------------------------------------- the library copy

namespace mixes {
struct Inputs;
}

class MusicLibrary {
public:
    explicit MusicLibrary(Database& db) : db_(db) {}

    struct Counts {
        int artists = 0;
        int albums = 0;
        int songs = 0;
    };

    // Copies one music library from the server: every album artist, album and song, replacing what was there.
    // progress(done, total) is called as the songs come in.
    // With full false and a copy less than a week old, only what changed since is asked for (new and changed
    // albums and songs, favourites and play counts); when the counts then don't match the server's, the ids are
    // compared, and what's gone is removed and what's missing asked for.
    Counts sync(Connector& connector, const Session& session, const std::string& accountId,
                const std::string& libraryId, const std::function<void(int, int)>& progress, bool full = true);

    // When each library of the account was last copied, and how much it holds.
    Json status(const std::string& accountId);

    // Lists, read from the copy. Each takes start, limit, search and sort from p.
    Json artists(const std::string& accountId, const Json& p);
    Json albums(const std::string& accountId, const Json& p);
    Json songs(const std::string& accountId, const Json& p);
    Json album(const std::string& accountId, const std::string& id);
    Json artist(const std::string& accountId, const std::string& id);
    Json search(const std::string& accountId, const std::string& query, int limit);
    // The songs of an album, an artist (all their albums, in order) or exactly these ids, ready to queue.
    std::vector<Json> songsOf(const std::string& accountId, const std::string& albumId, const std::string& artistId,
                              const std::vector<std::string>& ids);
    bool hasSongs(const std::string& accountId);

    // The server's playlists of songs and what's in them, replacing the copy.
    void syncPlaylists(Connector& connector, const Session& session, const std::string& accountId);
    // One playlist again, after it was changed.
    void syncPlaylist(Connector& connector, const Session& session, const std::string& accountId,
                      const std::string& playlistId);
    void forgetPlaylist(const std::string& accountId, const std::string& playlistId);
    Json playlists(const std::string& accountId, const Json& p);
    Json playlist(const std::string& accountId, const std::string& id);
    // Every genre with how many songs and albums it has, most songs first.
    Json genres(const std::string& accountId, const Json& p);
    // Where each letter starts in a list sorted by name: [{letter, start}], "#" for digits and symbols.
    Json letters(const std::string& accountId, const std::string& kind, const Json& p);
    // Keeps the copy in step after the server was told.
    void setFavorite(const std::string& accountId, const std::string& id, bool favorite);
    void played(const std::string& accountId, const std::string& songId);

    // The listening log: a song heard (finished, or how far it got before a skip).
    void recordListen(const std::string& accountId, const std::string& songId, int64_t playedMs, int64_t durationMs,
                      bool finished);
    // What not to play: kind "song" or "artist". Unblocking also takes "skips": a song left out for being skipped
    // twice lately is let back in (the skips before now stop counting).
    void block(const std::string& accountId, const std::string& kind, const std::string& id, const std::string& name);
    void unblock(const std::string& accountId, const std::string& kind, const std::string& id);
    Json blocked(const std::string& accountId);

    // The taste across devices (music.taste.sync): this device's listens (the newest 3000 of the last two years),
    // blocks and unblocks, small enough for the server's display preferences; and another device's, added here
    // (listens already here are skipped; of a block and an unblock, the later wins). Returns how many listens were new.
    Json tasteExport(const std::string& accountId, const std::string& deviceName);
    int tasteImport(const std::string& accountId, const std::string& deviceId, const Json& payload);

    // For You's inputs: every song (with its album's year and the analyzer's tempo and energy), the listening log
    // oldest first, the blocked songs and artists, and the songs played lately (newest first).
    void mixInputs(const std::string& accountId, mixes::Inputs& out);
    // Songs from the copy in this order (the ones missing are left out).
    Json songsById(const std::string& accountId, const std::vector<std::string>& ids);

    // The music analyzer's [bpm, energy, beat ms, first beat ms] for a song, or null.
    Json analysis(const std::string& accountId, const std::string& songId);

    // A song from the copy, or null.
    Json song(const std::string& accountId, const std::string& id);

    // Lyrics kept from an earlier lookup: {text, timed, source, fetchedAt}, or null.
    Json savedLyrics(const std::string& accountId, const std::string& songId);
    void saveLyrics(const std::string& accountId, const std::string& songId, const std::string& text, bool timed,
                    const std::string& source);

    // The analyzer's analysis.json for this account's server, replacing what was kept. Returns how many songs.
    int storeAnalysis(const std::string& accountId, const Json& analysis);
    // Sorts every song (and album) into its genre families. Runs after each sync.
    void classifyFamilies(const std::string& accountId);
    // How well known each artist is, keyed by taste_picker::normName (the analyzer's Deezer fans).
    std::unordered_map<std::string, int> fans(const std::string& accountId);
    // The first-run picker's library: every artist with song counts by family.
    void pickerInputs(const std::string& accountId, std::vector<taste_picker::Song>& out);
    // Artist pictures by taste_picker::normName, and album pictures by album id, for the picker.
    std::unordered_map<std::string, std::string> artistImages(const std::string& accountId);
    std::string albumImage(const std::string& accountId, const std::string& albumId);
    // What each artist plays (family shares by taste_picker::normName), from MusicBrainz's genres kept here.
    std::unordered_map<std::string, std::map<std::string, double>> artistPriors();
    // Well-known artists whose genres haven't been looked up (or not for half a year), best known first: key, name.
    std::vector<std::pair<std::string, std::string>> artistsNeedingGenres(const std::string& accountId, size_t limit);
    void storeArtistGenres(const std::string& key, const Json& tags);
    // Where this song's waveform is in the analyzer's waves file (a record number), or -1.
    int waveRecord(const std::string& accountId, const std::string& songId);
    // A waveform kept from earlier (140 values, 0.04 to 1), or empty.
    std::vector<double> savedWave(const std::string& accountId, const std::string& songId);
    void saveWave(const std::string& accountId, const std::string& songId, const std::string& bytes);

    // How long the copy waits before asking again for a page that got no answer; each pause after is twice as
    // long, five pauses in all (then it gives up). Tests make it short.
    void setRetryDelay(std::chrono::milliseconds first) { retryDelay_ = first; }

private:
    std::chrono::milliseconds retryDelay_{1500};
    void syncChanges(Connector& connector, const Session& session, const std::string& accountId,
                     const std::string& libraryId, long long since, const std::function<void(int, int)>& progress);
    void storeArtist(const std::string& accountId, const std::string& libraryId, const MediaItem& a, int albums);
    void storeAlbum(const std::string& accountId, const std::string& libraryId, const MediaItem& a);
    void storeSong(const std::string& accountId, const std::string& libraryId, const MediaItem& s);
    void countAlbums(const std::string& accountId, const std::string& libraryId);
    void markSynced(const std::string& accountId, const std::string& libraryId);
    Database& db_;
};

// ---------------------------------------------------------------- the queue

// The songs to play, in order. Shuffling makes a second order (the song playing first, the rest mixed up) and
// keeps the first: songs can be moved, added and removed in either, and turning shuffle off goes back to the
// album order from the song playing. Each entry has its own id, so the same song can be queued twice.
class MusicQueue {
public:
    enum class Repeat { Off, All, One };

    struct Entry {
        std::string id;
        Json song;
    };

    MusicQueue();
    // Starts over with songs, playing songs[start] first.
    void set(std::vector<Json> songs, int start, bool shuffle);
    // Adds songs after the one playing (next) or at the end.
    void add(std::vector<Json> songs, bool next);
    // Moves the entry at position from to position to, in the order the queue plays (the shuffled one when
    // shuffled). False when either is outside the queue.
    bool move(int from, int to);
    bool remove(const std::string& entryId);
    void clear();
    void setShuffle(bool on);
    void setRepeat(Repeat repeat);
    bool shuffle() const { return shuffle_; }
    Repeat repeat() const { return repeat_; }

    bool empty() const { return original_.empty(); }
    size_t size() const { return original_.size(); }
    const Entry* current() const;
    int currentIndex() const;
    const Entry* find(const std::string& entryId) const;
    bool jump(const std::string& entryId);
    // What plays after the current entry (the same one with Repeat::One; the first again with Repeat::All).
    const Entry* peekNext() const;
    // Moves on to peekNext(); false at the end.
    bool advance();
    // Back one (to the last with Repeat::All); false at the start.
    bool back();
    // The entries in the order they play.
    std::vector<const Entry*> order() const;

    Json toJson() const;
    // For the database: everything, to be loaded back after the app restarts.
    Json save() const;
    void load(const Json& saved);
    void seed(uint32_t seed) { rng_.seed(seed); }

private:
    const std::vector<std::string>& playOrder() const { return shuffle_ ? shuffled_ : original_; }
    std::vector<std::string>& playOrder() { return shuffle_ ? shuffled_ : original_; }
    int positionOf(const std::string& id) const;
    std::string newId();
    void reshuffle();
public:
    // Puts the shuffled order in an order that mixes (Automix's "pick songs that mix"): what's played stays where it
    // was, then the song playing, then neighbours with close tempos. bpm: a song's tempo, or nothing when unmeasured
    // (those go last).
    void arrange(const std::function<std::optional<double>(const Json& song)>& bpm);

    std::map<std::string, Entry> entries_;
    std::vector<std::string> original_;
    std::vector<std::string> shuffled_;
    std::string current_;
    bool shuffle_ = false;
    Repeat repeat_ = Repeat::Off;
    uint64_t nextId_ = 1;
    std::mt19937 rng_;
};

const char* repeatId(MusicQueue::Repeat r);  // "off", "all", "one"
std::optional<MusicQueue::Repeat> repeatFromId(const std::string& id);

// ---------------------------------------------------------------- the player

// The audio settings (Profile): the sound chain, leveling, crossfade and the volume.
struct MusicSettings {
    int crossfadeSec = 0;            // 0 = gapless, back to back
    bool crossfadeSameAlbum = true;   // also blend songs of the same album (with Automix too; the DJ always blends)
    bool automix = true;             // always blend, fitted to each change
    // Pick songs that mix: shuffles and radio put close tempos side by side, and in a playlist a song coming up
    // soon that blends better moves up to play next.
    bool automixOrder = true;
    int automixBeats = 16;           // a beat-matched blend's length: 8, 16 or 32 beats
    std::string automixStyle = "mix";  // "mix" (the best for each change), "blend", "bassswap", "filter", "echo"
    int automixStretch = 8;          // how far a song's tempo may be nudged to match the next, in percent (2–16)
    std::string djVoice;             // the PC voice the DJ speaks with (the companion's voice id); "" = the phone's
    std::string djMood = "normal";
    // When the PC voice can't make a line in time: true, another voice says it (the phone's own, or Sidecar's
    // backup voice); false (the default), the DJ leaves that line out, so its voice never changes mid-session.
    bool djFallback = false;
    // What happens when the queue runs out (hold the repeat button): "off", "sonic", "similar", "continuous",
    // "album", "reshuffle", "random".
    std::string radioMode = "off";   // how the DJ talks: "normal", "hype", "chill", "sassy", "angry", "sad", "funny"
    std::string leveling = "track";   // "off", "track" (the server's per-song gain)
    float volume = 1.f;
    // Playback: speed (0.5..3) and pitch (0.5..2) set apart, 1 = as recorded; skipping long silences.
    float speed = 1.f;
    float pitch = 1.f;
    bool skipSilence = false;
    // The most a song is streamed at, in kbit/s (0 = the file as it is): on Wi-Fi and on mobile data.
    int streamKbps = 0;
    int mobileKbps = 192;
    // Lyrics may be looked for on LRCLIB when the server has none.
    bool onlineLyrics = true;
    // Now playing: the screen stays on while it shows; the song as a spinning record (else its square cover); the
    // visualizer round the cover and the play button.
    bool keepScreenOn = true;
    bool discArt = true;
    bool vizPulse = true;
    // The sound chain, as Sonica's SoundSettings: eq {on, bands[10], preamp, bass, treble}, mono, balance, width,
    // crossfeed.
    Json sound = Json::object();

    static MusicSettings fromJson(const Json& j);
    Json toJson() const;
};

// The Automix settings as every app shows them (music.automix): rows of {setting, kind "switch" or "choice",
// title, detail or note, value, options [{value, title}]}, only the ones that apply to these settings.
Json automixSettings(const MusicSettings& s);

// What the music player needs from the core.
struct MusicHost {
    std::function<PlaybackInfo(const std::string& accountId, const std::string& itemId, int64_t startMs)> playbackInfo;
    // The song's file straight away, without asking the server first; nothing when it has to be asked (a bit-rate
    // cap, or a server that needs it).
    std::function<std::optional<PlaybackInfo>(const std::string& accountId, const std::string& itemId)> quickStream;
    // A song's beat (beat length and the time of one beat in ms, energy 0–1) from the music analyzer, for
    // beat-matched Automix blends; nothing when it hasn't been measured.
    struct Beat {
        float period = 0, phase = 0, energy = -1;
    };
    std::function<std::optional<Beat>(const std::string& accountId, const std::string& itemId)> beat;
    std::function<void(const std::string& accountId, const PlaybackReport& report)> report;
    std::function<std::unique_ptr<ByteStream>(const std::string& url, const Headers& headers)> openStream;
    std::function<void(const std::string& type, const Json& data)> emit;
    std::function<void(const Json& saved)> saveQueue;
    // A song played to its end (for the copy's play counts and Recently played).
    std::function<void(const std::string& accountId, const std::string& itemId)> played;
    // Every song heard, played through or not: how far it got, of how long (for the listening log).
    std::function<void(const std::string& accountId, const std::string& itemId, int64_t playedMs, int64_t durationMs,
                       bool finished)> listened;
    // One of the DJ's lines in the PC voice (made by the companion on the server), as a WAV file on the phone; ""
    // when there's no PC voice or it couldn't make it. Blocking (it can take a while): called off the player's lock.
    std::function<std::string(const std::string& accountId, const std::string& text)> djVoice;
    // Tells the PC voice a line is coming, so it loads (or stays loaded) while the writer works. Quick, off the lock.
    std::function<void(const std::string& accountId)> djWarm;
    // The DJ's line said better by the PC's writer (the companion's /dj/write), from the phone's own line and the facts
    // behind it. The phone's line back when there's no writer or it wouldn't vouch for its own. Blocking, off the lock.
    std::function<std::string(const std::string& accountId, const std::string& draft, const Json& facts)> djWrite;
    // Radio: the songs to add as the queue runs out, in the mode (MusicSettings::radioMode). original: the song ids
    // the listener queued (not radio's own), inQueue: every id queued, current: the one playing. Blocking, off the lock.
    std::function<std::vector<Json>(const std::string& accountId, const std::string& mode, const std::vector<std::string>& original,
                                    const std::vector<std::string>& inQueue, const std::string& current)> radioMore;
    // Sing mode's PC vocals: asks the PC companion to split a song into music and vocals (one 4-channel file).
    // Answers {"state": "working", "progress": 0–1} while it works, {"state": "done", "url", "headers"} when ready,
    // or {"state": "error"} (not on the server, the PC off, failed). One quick request: the player asks again.
    std::function<Json(const std::string& accountId, const std::string& itemId, bool soon)> stems;
};

class MusicPlayer {
public:
    // output: "default" (the phone's speakers or headphones), "null" (testing: a pretend sound card).
    MusicPlayer(MusicHost host, const std::string& output);
    ~MusicPlayer();
    MusicPlayer(const MusicPlayer&) = delete;
    MusicPlayer& operator=(const MusicPlayer&) = delete;

    // False on builds without the players (they answer Unsupported).
    static bool available();

    // Brings back the queue saved before the app last closed (paused, where it was).
    void restore(const Json& saved);

    // startMs: where in the first song to begin.
    void play(std::vector<Json> songs, int start, bool shuffle, int64_t startMs = 0);
    void pause();
    void resume();
    void toggle();
    void next();
    void previous();
    void seek(int64_t ms);
    void stop();
    bool jump(const std::string& entryId);

    void add(std::vector<Json> songs, bool next);
    bool move(int from, int to);
    bool remove(const std::string& entryId);
    void clearQueue();
    void setShuffle(bool on);
    void setRepeat(MusicQueue::Repeat repeat);

    void setSettings(const MusicSettings& settings);
    // The sleep timer: pause after minutes (fading out over the last 30 seconds when fade), or at the end of the
    // song playing (minutes < 0). minutes 0 turns it off. state() says what's set ("sleep").
    void setSleep(int minutes, bool fade);
    // Sing mode: how loud the vocals stay, 0 (gone) to 1 (off). Not saved: each listen starts without it.
    void setVocals(float level);
    // The DJ: every change blends, and as each song starts the DJ has something to say about it ("music.dj.say"
    // events with the text, for the app to speak). Ducking turns the music down while it talks.
    void setDj(bool on);
    // The DJ's hello as its first song starts: in the PC voice when one is chosen (said once it's made, within a
    // minute; left out after that unless djFallback), else the phone's.
    void djOpen(const std::string& text);
    // The DJ's set playing now (music.state "djSet", its title).
    void setDjSet(const std::string& title);
    // "Switch it up": everything queued after the song playing makes way for songs, the first of which plays now, and
    // the DJ says `say` ("music.dj.say": text, and wav when the PC voice made it) as it starts.
    void djSwitch(std::vector<Json> songs, const std::string& set, Json say);
    void setDuck(bool on);
    // The visualizer: bands (40 Hz–16 kHz) of what's playing now, 0..1.
    std::vector<float> spectrum(int bands) const;
    // The visualizer's levels as Sonicwave reads them (45 Hz–10 kHz, not scaled to the moment), 0..1.
    std::vector<float> levels(int bands) const;
    MusicSettings settings() const;

    // The DJ Deck: a song opened to be read from the start into memory (song: as the library lists it, or a local
    // song with its streamUrl). Blocking (it reads the network). Null and error set when it can't be played.
    std::unique_ptr<sonica::Decoder> openSong(const Json& song, std::string* error);
    // Hands the player's output to another source (the DJ Deck's mix: frames of stereo at rate), or back with
    // nullptr. The queue stays as it is; pause it first.
    void setExternal(std::function<void(float* out, int frames, int rate)> render);

    Json state() const;
    Json queue() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace firefin
