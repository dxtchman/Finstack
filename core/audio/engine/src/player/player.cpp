// The music player's mixer and lanes, translated from DesktopEngine.kt. The Kotlin decoder ran on its own thread
// and the mixer wrote to a blocking output; here each song's Source decodes ahead on its own thread, and the mixer
// fills a ring that the sound card's callback empties (AudioOutput calls back and must never wait).
#include "sonica/player.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "sonica/audio_output.hpp"
#include "sonica/dsp/resampler.hpp"
#include "sonica/dsp/sound_chain.hpp"
#include "sonica/dsp/stretch.hpp"
#include "sonica/dsp/vocal_cut.hpp"
#include "sonica/ring_buffer.hpp"

namespace sonica {

namespace {

using Clock = std::chrono::steady_clock;
using std::chrono::milliseconds;

/** Frames the mixer makes at a time. */
constexpr int kBlock = 512;
/** Frames read from a song at a time. */
constexpr int kRead = 4096;
/** How far ahead each song decodes, in seconds. */
constexpr int kAheadSec = 5;
/** The ring is made once, big enough for the buffer at the highest rate a card runs at. */
constexpr int kMaxRate = 192000;
/** The echo's time when the beat isn't known (ms). */
constexpr float kEchoFallbackMs = 250.f;
/** How far an external source (the DJ Deck) is made ahead of the card: little, so a hand on it is heard quickly. */
constexpr int kExternalAheadMs = 40;

/** Interleaved stereo frames waiting their turn. */
class Fifo {
public:
    void push(const float* src, int frames) { buf_.insert(buf_.end(), src, src + static_cast<size_t>(frames) * 2); }
    int pull(float* dst, int max, int at) {
        const int n = std::min(max, available());
        std::copy_n(buf_.data() + read_, static_cast<size_t>(n) * 2, dst + static_cast<size_t>(at) * 2);
        read_ += static_cast<size_t>(n) * 2;
        if (read_ == buf_.size()) {
            buf_.clear();
            read_ = 0;
        } else if (read_ > 65536) {
            buf_.erase(buf_.begin(), buf_.begin() + static_cast<std::ptrdiff_t>(read_));
            read_ = 0;
        }
        return n;
    }
    int available() const { return static_cast<int>((buf_.size() - read_) / 2); }
    void clear() {
        buf_.clear();
        read_ = 0;
    }

private:
    std::vector<float> buf_;
    size_t read_ = 0;
};

/** One song, opened and decoded ahead on its own thread. */
class Source {
public:
    Source(PlayerItem item, int64_t startMs) : item_(std::move(item)), startMs_(startMs), baseMs_(startMs) {
        thread_ = std::thread([this] { run(); });
    }

    ~Source() {
        close();
        if (thread_.joinable()) thread_.join();
    }

    Source(const Source&) = delete;
    Source& operator=(const Source&) = delete;

    const PlayerItem& item() const { return item_; }
    const std::string& key() const { return item_.key; }
    bool opened() const { return opened_.load(std::memory_order_acquire); }
    /** Opened, or gave up. */
    bool ready() const { return opened() || failed_.load(std::memory_order_acquire); }
    bool failed() const { return failed_.load(std::memory_order_acquire); }
    // Set before opened() turns true, never changed after.
    int rate() const { return rate_; }
    int channels() const { return channels_; }
    const SourceFormat& format() const { return format_; }
    std::optional<float> tagGainDb() const { return tagGainDb_; }
    int64_t durationMs() const { return opened() && durationMs_ > 0 ? durationMs_ : item_.durationMs; }

    /** Where the next frame read is in the song. */
    double positionMs() const {
        std::lock_guard<std::mutex> g(m_);
        return rate_ > 0 ? baseMs_ + static_cast<double>(delivered_) * 1000.0 / rate_ : static_cast<double>(baseMs_);
    }
    int64_t remainingMs() const { return durationMs() - static_cast<int64_t>(positionMs()); }

    std::string error() const {
        std::lock_guard<std::mutex> g(m_);
        return error_;
    }

    /** Up to max frames into dst: the count, 0 when none are ready yet, -1 at the end. */
    int read(float* dst, int max) {
        std::lock_guard<std::mutex> g(m_);
        if (channels_ <= 0) return failed_ ? -1 : 0;
        const size_t ch = static_cast<size_t>(channels_);
        const int have = static_cast<int>((buf_.size() - read_) / ch);
        if (have == 0) return ended_ ? -1 : 0;
        const int n = std::min(max, have);
        std::copy_n(buf_.data() + read_, static_cast<size_t>(n) * ch, dst);
        read_ += static_cast<size_t>(n) * ch;
        if (read_ == buf_.size()) {
            buf_.clear();
            read_ = 0;
        } else if (read_ > 262144) {
            buf_.erase(buf_.begin(), buf_.begin() + static_cast<std::ptrdiff_t>(read_));
            read_ = 0;
        }
        delivered_ += n;
        cv_.notify_all();
        return n;
    }

    /** Jumps to ms: what was decoded ahead is dropped, the thread seeks. */
    void seek(int64_t ms) {
        std::lock_guard<std::mutex> g(m_);
        gen_++;
        seekTo_ = std::max<int64_t>(0, ms);
        buf_.clear();
        read_ = 0;
        baseMs_ = seekTo_;
        delivered_ = 0;
        ended_ = failed_;
        cv_.notify_all();
    }

    /** From any thread, without waiting: the thread stops (a read in progress is aborted). */
    void close() {
        std::lock_guard<std::mutex> g(m_);
        stop_ = true;
        if (decoder_) decoder_->abort();
        cv_.notify_all();
    }

private:
    void run() {
        uint64_t gen = 0;
        {
            std::lock_guard<std::mutex> g(m_);
            gen = gen_;
        }
        std::string err;
        std::unique_ptr<Decoder> d;
        if (item_.open) d = item_.open(startMs_, &err);
        {
            std::lock_guard<std::mutex> g(m_);
            if (stop_) return;
            if (!d) {
                error_ = err.empty() ? "The song couldn't be opened" : err;
                ended_ = true;
                failed_.store(true, std::memory_order_release);
                return;
            }
            decoder_ = std::move(d);
            rate_ = decoder_->rate();
            channels_ = decoder_->channels();
            format_ = decoder_->format();
            tagGainDb_ = decoder_->tagGainDb();
            durationMs_ = decoder_->durationMs();
            if (gen == gen_) baseMs_ = static_cast<int64_t>(decoder_->positionMs());
            capacity_ = static_cast<size_t>(rate_) * static_cast<size_t>(channels_) * kAheadSec;
        }
        opened_.store(true, std::memory_order_release);
        Decoder* dec = decoder_.get();
        std::vector<float> chunk;
        while (true) {
            int64_t seekTo = -1;
            {
                std::unique_lock<std::mutex> lk(m_);
                cv_.wait(lk, [&] {
                    return stop_ || seekTo_ >= 0 || (!ended_ && buf_.size() - read_ < capacity_);
                });
                if (stop_) break;
                gen = gen_;
                seekTo = seekTo_;
                seekTo_ = -1;
            }
            if (seekTo >= 0) {
                const bool ok = dec->seek(seekTo);
                std::lock_guard<std::mutex> g(m_);
                if (gen != gen_) continue;  // seeked again meanwhile
                if (!ok) {
                    error_ = dec->error().empty() ? "Couldn't seek in the song" : dec->error();
                    ended_ = true;
                }
                continue;
            }
            chunk.clear();
            const int n = dec->read(chunk);
            std::lock_guard<std::mutex> g(m_);
            if (stop_) break;
            if (gen != gen_) continue;  // decoded from before a seek
            if (n > 0) {
                buf_.insert(buf_.end(), chunk.begin(), chunk.begin() + static_cast<std::ptrdiff_t>(n) * channels_);
            } else if (n == 0) {
                ended_ = true;
            } else {
                error_ = dec->error().empty() ? "The song couldn't be read" : dec->error();
                ended_ = true;
            }
        }
    }

    PlayerItem item_;
    const int64_t startMs_;
    std::thread thread_;
    mutable std::mutex m_;
    std::condition_variable cv_;
    std::unique_ptr<Decoder> decoder_;
    std::atomic<bool> opened_{false};
    std::atomic<bool> failed_{false};
    int rate_ = 0;
    int channels_ = 0;
    SourceFormat format_;
    std::optional<float> tagGainDb_;
    int64_t durationMs_ = 0;
    std::vector<float> buf_;
    size_t read_ = 0;
    size_t capacity_ = 0;
    int64_t baseMs_ = 0;
    int64_t delivered_ = 0;
    int64_t seekTo_ = -1;
    uint64_t gen_ = 0;
    bool ended_ = false;
    bool stop_ = false;
    std::string error_;
};

/** Speed and pitch (1 = as recorded) and skipping silence, for every song from the next block on. */
struct Playback {
    float speed = 1.f;
    float pitch = 1.f;
    bool skipSilence = false;
    float vocals = 1.f;  // sing mode: how loud the vocals stay (1 = untouched)
};

/**
 * One song's path to the mixer: its sound chain, then (when asked) silence skipping and the time stretch, the
 * resampler to the output's rate (which also does the pitch), what's ready to mix.
 */
class Lane {
public:
    explicit Lane(std::unique_ptr<Source> src) : src_(std::move(src)) {}

    SoundChain chain;
    /** The output rate this song asked for when it started (blended-in songs keep the rate already open). */
    int wantRate = 0;
    /** True once anything changed the samples (EQ, leveling, resampling). */
    bool altered = false;

    Source& src() { return *src_; }
    const Source& src() const { return *src_; }
    const std::string& key() const { return src_->key(); }
    bool ready() const { return src_->ready(); }
    std::unique_ptr<Source> take() { return std::move(src_); }

    /** Swaps in the next song's source, keeping the filters' and resampler's state: a seamless join. Returns
     *  the old one. */
    std::unique_ptr<Source> follow(std::unique_ptr<Source> next) {
        std::unique_ptr<Source> old = std::move(src_);
        src_ = std::move(next);
        seen_ = -1;
        drained_ = false;
        return old;
    }

    void reset() {
        fifo_.clear();
        if (resampler_) resampler_->reset();
        stretch_.reset();
        quietRun_ = 0;
        chain.flush();
        drained_ = false;
    }

    /** Song time per output time: the speed it plays at (for the position). */
    double speed() const { return speed_; }

    /** Automix: this song's tempo against its own, to match the song it blends with (1 = its own). */
    void setRatio(double r) { ratio_ = std::clamp(r, 0.8, 1.25); }
    /** The blend is over: from here it eases back to its own tempo over 8 seconds, however far off it is. */
    void startEase() { easeStep_ = std::max(std::fabs(ratio_ - 1.0) / 8.0, 0.001); }
    /** After a blend: back towards its own tempo, a little each block. */
    void easeRatio(int frames, int outRate) {
        if (ratio_ == 1.0 || outRate <= 0) return;
        const double step = easeStep_ * frames / outRate;
        ratio_ = ratio_ > 1.0 ? std::max(1.0, ratio_ - step) : std::min(1.0, ratio_ + step);
    }
    /** A beat-matched start: the song's first ms are left out, so its beats land on the other song's. */
    void skipStart(double ms) { skipMs_ = std::max(0.0, ms); }

    /**
     * Renders up to frames frames at outR into dst. Returns frames made (0 while loading), or -1 when the song
     * is over. onEnd is asked for the next song when this one runs out (null = none); old sources go to bury.
     */
    template <typename OnEnd, typename Bury>
    int render(float* dst, int frames, int outR, const SoundSettings& sound, int soundVersion, const Playback& pb,
               OnEnd&& onEnd, Bury&& bury) {
        if (!src_->opened()) return src_->failed() ? -1 : 0;
        stages(outR, pb);
        altered = resampler_ != nullptr || stretching_;
        int made = 0;
        while (made < frames) {
            const int got = pullOut(dst, made, frames - made);
            if (got > 0) {
                made += got;
                continue;
            }
            if (drained_) break;
            const int ch = src_->channels();
            // 4-channel stems: the vocals are mixed in at the Sing slider's level by the sound chain.
            const bool stems = ch == 4;
            const float stemVocals = stems ? pb.vocals : 1.f;
            if (seen_ != soundVersion || std::fabs(stemVocals - chainVocals_) > 1e-4f) configure(sound, soundVersion, stemVocals);
            if (inBuf_.size() < static_cast<size_t>(kRead) * ch) inBuf_.resize(static_cast<size_t>(kRead) * ch);
            int n = src_->read(inBuf_.data(), kRead);
            if (n == 0) break;
            if (n > 0 && skipMs_ > 0 && src_->rate() > 0) {
                skipFrames_ = static_cast<int64_t>(std::llround(skipMs_ * src_->rate() / 1000.0));
                skipMs_ = 0;
            }
            if (n > 0 && skipFrames_ > 0) {
                const int drop = static_cast<int>(std::min<int64_t>(skipFrames_, n));
                skipFrames_ -= drop;
                n -= drop;
                if (n == 0) continue;
                std::memmove(inBuf_.data(), inBuf_.data() + static_cast<size_t>(drop) * ch, static_cast<size_t>(n) * ch * sizeof(float));
            }
            if (n < 0) {
                std::unique_ptr<Source> next = onEnd(src_->rate(), ch);
                if (next) {
                    bury(follow(std::move(next)));
                    continue;
                }
                drainStages();
                drained_ = true;
                continue;
            }
            if (proc_.size() < static_cast<size_t>(n) * std::max(ch, 2))
                proc_.resize(static_cast<size_t>(n) * std::max(ch, 2));
            chain.process(inBuf_.data(), ch, n, proc_.data());
            if (chain.altered()) altered = true;
            if (!stems && (pb.vocals < 0.999f || vocalsOn_)) {
                // Sing mode, glided in and out; switched off once fully back at 1.
                vocalCut_.configure(static_cast<double>(rate_));
                vocalCut_.process(proc_.data(), n, pb.vocals);
                vocalsOn_ = pb.vocals < 0.999f || vocalsFade_-- > 0;
                if (pb.vocals < 0.999f) vocalsFade_ = 64;
                altered = true;
            }
            const int kept = pb.skipSilence ? skipQuiet(proc_.data(), n) : n;
            if (kept < n) altered = true;
            feed(proc_.data(), kept);
        }
        if (made == 0 && drained_) return -1;
        return made;
    }

    /** The song position of the last frame made, in ms. */
    double songMs() const {
        double pos = src_->positionMs();
        if (stretching_ && rate_ > 0) pos -= stretch_.pendingInput() * 1000.0 / rate_;
        if (outRate_ > 0) pos -= fifo_.available() * 1000.0 / outRate_ * speed_;
        return pos;
    }

private:
    void configure(const SoundSettings& sound, int soundVersion, float vocals = 1.f) {
        seen_ = soundVersion;
        chainVocals_ = vocals;
        const PlayerItem& item = src_->item();
        const float g = item.gainDb ? *item.gainDb : 0.f;
        SoundSettings s = sound;
        s.replayGainDb = sound.bitPerfect ? 0.f : g;
        s.vocals = vocals;
        chain.configure(s, static_cast<double>(src_->rate()));
    }

    /**
     * Sets the stretch and the resampler up for the song's rate, the output's, the speed and the pitch. Pitch p
     * with speed s: stretched by s / p, then resampled as if the song's rate were p times its own (which makes it
     * p times faster and higher). Both at 1: neither is used, and the sound stays untouched.
     */
    void stages(int outR, const Playback& pb) {
        if (src_->rate() != rate_ || !stretchReady_) {
            stretch_.configure(src_->rate());
            stretchReady_ = true;
        }
        rate_ = src_->rate();
        outRate_ = outR;
        const double pitch = std::clamp(static_cast<double>(pb.pitch), 0.5, 2.0);
        const double speed = std::clamp(static_cast<double>(pb.speed), 0.5, 3.0) * ratio_;
        const double tempo = speed / pitch;
        const bool stretch = std::fabs(tempo - 1.0) > 1e-3;
        if (stretching_ && !stretch) {
            // Back to normal speed: what the stretch holds goes on first.
            stretch_.drain();
            moveStretched();
        }
        stretching_ = stretch;
        if (stretch) stretch_.setTempo(tempo);
        speed_ = speed;
        const double inRate = rate_ * pitch;
        if (std::fabs(inRate - outR) > 0.5) {
            if (!resampler_) resampler_ = std::make_unique<Resampler>(2);
            resampler_->setRates(inRate, static_cast<double>(outR));
        } else if (resampler_) {
            // No longer needed (back at the song's own rate): let what it holds out, then go straight through.
            resampler_->drain();
            tmp_.resize(static_cast<size_t>(kRead) * 2);
            while (true) {
                const int k = resampler_->pull(tmp_.data(), kRead, 0);
                if (k <= 0) break;
                fifo_.push(tmp_.data(), k);
            }
            resampler_.reset();
        }
    }

    int pullOut(float* dst, int at, int max) {
        int n = fifo_.pull(dst, max, at);
        if (n < max && resampler_) n += resampler_->pull(dst, max - n, at + n);
        return n;
    }

    void feed(const float* src, int n) {
        if (stretching_) {
            stretch_.push(src, n);
            moveStretched();
            return;
        }
        toOutput(src, n);
    }

    void toOutput(const float* src, int n) {
        if (n <= 0) return;
        if (resampler_) {
            resampler_->push(src, n);
        } else {
            fifo_.push(src, n);
        }
    }

    /** What the stretch has made, on to the resampler (or straight out). */
    void moveStretched() {
        if (tmp_.size() < static_cast<size_t>(kRead) * 2) tmp_.resize(static_cast<size_t>(kRead) * 2);
        while (true) {
            const int k = stretch_.pull(tmp_.data(), kRead, 0);
            if (k <= 0) break;
            toOutput(tmp_.data(), k);
        }
    }

    /**
     * Skip silence: after 300 ms below -55 dB, the rest of a quiet stretch is left out until the sound comes back
     * (so a song's ending, a long gap or a hidden track's wait goes by quickly). Works in place; returns how many
     * frames are kept.
     */
    int skipQuiet(float* buf, int n) {
        constexpr float kQuiet = 0.0018f;  // -55 dBFS
        const int keep = std::max(1, rate_ * 300 / 1000);
        int w = 0;
        for (int i = 0; i < n; i++) {
            const float l = buf[i * 2], r = buf[i * 2 + 1];
            if (std::fabs(l) < kQuiet && std::fabs(r) < kQuiet) {
                if (++quietRun_ > keep) continue;
            } else {
                quietRun_ = 0;
            }
            buf[w * 2] = l;
            buf[w * 2 + 1] = r;
            w++;
        }
        return w;
    }

    void drainStages() {
        if (stretching_) {
            stretch_.drain();
            moveStretched();
        }
        if (resampler_) resampler_->drain();
    }

    std::unique_ptr<Source> src_;
    Fifo fifo_;
    std::unique_ptr<Resampler> resampler_;
    Stretch stretch_;
    VocalCut vocalCut_;
    float chainVocals_ = 1.f;  // the vocals level the chain was set up with (for stems)
    bool vocalsOn_ = false;
    int vocalsFade_ = 0;  // blocks to keep going after sing mode ends, for the glide back
    bool stretchReady_ = false;
    bool stretching_ = false;
    double speed_ = 1.0;
    double ratio_ = 1.0;  // Automix's tempo match
    double easeStep_ = 0.01;  // how fast the tempo goes back to its own after a blend, per second
    double skipMs_ = 0;       // left out at the start (a beat-matched blend), until the song's rate is known
    int64_t skipFrames_ = 0;
    int quietRun_ = 0;
    int rate_ = 0;
    int outRate_ = 0;
    int seen_ = -1;
    bool drained_ = false;
    std::vector<float> inBuf_;
    std::vector<float> proc_;
    std::vector<float> tmp_;
};

/** Where each block is in which song, to know what the speakers are playing now. */
struct Mark {
    int64_t frame = 0;
    std::string key;
    double songMs = 0;
    int64_t durationMs = 0;
    double speed = 1.0;  // song time per output time
};

struct Blend {
    automix::Plan plan;
    int64_t startFrame = 0;
    int64_t frames = 1;
    std::string fromKey;
    std::string toKey;
    automix::Mix mix;
};

std::string khz(int r) {
    if (r % 1000 == 0) return std::to_string(r / 1000) + " kHz";
    const int tenths = r / 100;
    return std::to_string(tenths / 10) + "." + std::to_string(tenths % 10) + " kHz";
}

} // namespace

struct Player::Impl {
    explicit Impl(const Config& c) : config(c), ring(static_cast<size_t>(kMaxRate) * 2 * std::max(c.bufferMs, 20) / 1000 + kBlock * 4) {
        mixA.assign(kBlock * 2, 0.f);
        mixB.assign(kBlock * 2, 0.f);
        mixer = std::thread([this] { mixLoop(); });
        reaper = std::thread([this] { reapLoop(); });
    }

    ~Impl() {
        {
            std::lock_guard<std::mutex> g(lock);
            running = false;
            buryAllLocked();
        }
        cv.notify_all();
        deadCv.notify_all();
        if (mixer.joinable()) mixer.join();
        if (reaper.joinable()) reaper.join();
        if (out) {
            out->stop();
            out->close();
        }
    }

    const Config config;
    mutable std::mutex lock;
    std::condition_variable cv;
    bool running = true;
    std::thread mixer;
    std::thread reaper;
    std::mutex listenerLock;
    Listener listener;

    std::unique_ptr<Lane> cur;
    std::unique_ptr<Lane> incoming;
    std::optional<Blend> blend;
    std::optional<PlayerItem> nextItem;
    std::optional<automix::Plan> nextPlan;
    std::unique_ptr<Source> nextSrc;
    bool paused = true;
    float volume = 1.f;
    /** The volume (as heard: volume²) and the rate, for the card's side, which glides to it. */
    std::atomic<float> volumeTarget{1.f};
    std::atomic<int> cardRate{0};
    float volNow = 1.f;  // the card's side only
    SoundSettings sound;
    int soundVersion = 0;
    Playback playback;
    bool starved = false;

    // The output. The ring is the only thing the card's callback (or pull()) touches besides two atomics.
    std::unique_ptr<AudioOutput> out;
    int outRate = 0;
    int openedFor = 0;
    bool outRunning = false;
    Clock::time_point failedAt{};
    bool failReported = false;
    FloatRing ring;
    /** Frames the card has taken from the ring. */
    std::atomic<int64_t> consumed{0};
    /** The last frames sent out (mono), by frame number, for the visualizer's spectrum. */
    static constexpr int kHistory = 16384;
    std::vector<float> history = std::vector<float>(kHistory, 0.f);
    int64_t playedFrame = 0;  // what the speakers are playing, from trackLocked
    /** The card (or pull()) is to empty the ring at its next call: a jump (play, seek, stop). */
    std::atomic<bool> clearAsked{false};
    /** After a clear: the timeline restarts where the card is. */
    bool resync = false;
    /** When the card last took frames: once it stops (the ring ran dry), what it took plays out of its buffers. */
    int64_t lastConsumed = -1;
    Clock::time_point lastTake{};
    /** Frames put in the ring (on the card's timeline). */
    int64_t written = 0;

    std::deque<Mark> marks;
    std::deque<std::pair<int64_t, PlayerEvent>> events;
    std::string audibleKey;
    double audiblePos = 0;
    int64_t audibleDur = 0;
    std::optional<BlendState> blendView;
    std::string info;

    std::vector<float> mixA;
    std::vector<float> mixB;

    // Another source playing through the output instead of the songs (the DJ Deck), and a count of its changes, so a
    // block made while it was being swapped is dropped.
    External external;
    int externalGen = 0;
    /** The external source is making a block (outside the lock): it isn't let go of until it's done. */
    bool externalBusy = false;

    // Songs being closed: their threads are joined on the reaper thread, never while the lock is held.
    std::vector<std::unique_ptr<Source>> dead;
    std::condition_variable deadCv;

    // ------------------------------------------------------------------ helpers (lock held)

    void bury(std::unique_ptr<Source> s) {
        if (!s) return;
        s->close();
        dead.push_back(std::move(s));
        deadCv.notify_one();
    }

    void buryAllLocked() {
        if (cur) bury(cur->take());
        if (incoming) bury(incoming->take());
        bury(std::move(nextSrc));
        cur.reset();
        incoming.reset();
        blend.reset();
        blendView.reset();
        nextItem.reset();
        nextPlan.reset();
    }

    void flushLocked() {
        clearAsked.store(true, std::memory_order_release);
        resync = true;
        marks.clear();
    }

    void addEvent(PlayerEvent::Type type, const std::string& key, const std::string& message = {}) {
        PlayerEvent e;
        e.type = type;
        e.key = key;
        e.message = message;
        events.emplace_back(written, std::move(e));
    }

    void startOutput() {
        if (out && !outRunning && !config.manual) outRunning = out->start();
    }

    void stopOutput() {
        if (out && outRunning) out->stop();
        outRunning = false;
    }

    // ------------------------------------------------------------------ the card's side

    /** The card's callback, and pull(): takes what's in the ring, at the volume. Never waits. */
    int take(float* dst, int frames) {
        if (clearAsked.load(std::memory_order_acquire)) {
            ring.clear();
            clearAsked.store(false, std::memory_order_release);
        }
        const int got = static_cast<int>(ring.read(dst, static_cast<size_t>(frames) * 2) / 2);
        consumed.fetch_add(got, std::memory_order_acq_rel);
        // The volume here rather than in the mixer, so a change is heard at once instead of after the ring.
        const float vol = volumeTarget.load(std::memory_order_relaxed);
        if (vol != 1.f || volNow != 1.f) {
            const int r = cardRate.load(std::memory_order_relaxed);
            const float step = 4.f / static_cast<float>(r > 0 ? r : 48000);
            for (int f = 0; f < got; f++) {
                if (volNow != vol) volNow = std::fabs(vol - volNow) <= step ? vol : volNow + (vol > volNow ? step : -step);
                dst[f * 2] *= volNow;
                dst[f * 2 + 1] *= volNow;
            }
        }
        return got;
    }

    // ------------------------------------------------------------------ the mixer

    enum class OutputState { Ready, Wait, Failed };

    OutputState ensureOutput(int want, std::string* error) {
        if (config.manual) {
            if (outRate == want) return OutputState::Ready;
            // Another rate: let the card take everything at the old rate first.
            if (outRate != 0 && ring.readable() > 0) return OutputState::Wait;
            outRate = want;
            openedFor = want;
            marks.clear();
            return OutputState::Ready;
        }
        if (out && openedFor == want && !out->deviceLost()) return OutputState::Ready;
        if (out) {
            if (outRunning && !out->deviceLost() && ring.readable() > 0) return OutputState::Wait;
            out->stop();
            out->close();
            out.reset();
            outRunning = false;
            // Everything written has been heard.
            consumed.fetch_add(static_cast<int64_t>(ring.readable() / 2), std::memory_order_acq_rel);
            ring.clear();
        }
        if (Clock::now() - failedAt < milliseconds(1500)) return OutputState::Wait;
        auto fresh = std::make_unique<AudioOutput>();
        AudioOutput::Config c;
        c.sampleRate = want;
        c.channels = 2;
        c.deviceId = config.deviceId;
        c.nullBackend = config.nullBackend;
        std::string err;
        if (!fresh->open(c, [this](float* o, int frames, int channels) {
                const int got = take(o, frames);
                std::fill(o + static_cast<size_t>(got) * channels, o + static_cast<size_t>(frames) * channels, 0.f);
            }, &err)) {
            failedAt = Clock::now();
            if (error) *error = err.empty() ? "No sound output could be opened" : err;
            return OutputState::Failed;
        }
        out = std::move(fresh);
        openedFor = want;
        outRate = out->sampleRate();
        failReported = false;
        marks.clear();
        if (!paused) startOutput();
        return OutputState::Ready;
    }

    std::unique_ptr<Source> takeNext(int64_t startMs) {
        if (!nextItem) return nullptr;
        std::unique_ptr<Source> s;
        if (nextSrc && nextSrc->key() == nextItem->key) {
            s = std::move(nextSrc);
        } else {
            bury(std::move(nextSrc));
            s = std::make_unique<Source>(*nextItem, startMs);
        }
        return s;
    }

    /** Starts opening the next song in good time. */
    void preload(Lane& c) {
        if (!nextItem || nextSrc) return;
        const int64_t dur = c.src().durationMs();
        const int64_t lead = nextPlan ? std::max<int64_t>(0, dur - nextPlan->switchAt) + 25000 : 30000;
        if (c.src().remainingMs() < lead)
            nextSrc = std::make_unique<Source>(*nextItem, nextPlan ? nextPlan->nextStart : 0);
    }

    /** The next song, if it's ready and can follow on in the same lane (gapless). */
    std::unique_ptr<Source> takeNextIfReady(int rate, int channels) {
        if (!nextItem || !nextSrc) return nullptr;
        Source& d = *nextSrc;
        if (!d.opened() || d.key() != nextItem->key || d.rate() != rate || d.channels() != channels) return nullptr;
        const std::string key = nextItem->key;
        nextItem.reset();
        nextPlan.reset();
        addEvent(PlayerEvent::Type::Advanced, key);
        return std::move(nextSrc);
    }

    void startBlend(Lane& c, const automix::Plan& plan, int rate) {
        if (!nextItem) return;
        const std::string key = nextItem->key;
        auto src = takeNext(plan.nextStart);
        if (!src) return;
        incoming = std::make_unique<Lane>(std::move(src));
        incoming->wantRate = rate;
        // Beat-matched: the new song comes in at the old one's tempo, then eases back to its own.
        if (plan.beatMatched() && plan.ratio > 0.f) {
            incoming->setRatio(plan.ratio);
            // The mixer gets here up to a block after the switch (more after a seek past it): the new song starts
            // as far into its first bar, so its beats land on the old one's from the first.
            const double late = c.songMs() - static_cast<double>(plan.switchAt);
            const double bar = 4.0 * plan.beatPeriod * plan.ratio;
            if (late > 0 && bar > 0) incoming->skipStart(std::fmod(late * plan.ratio, bar));
        }
        // Started late (a seek past the start of the blend): blend over what's left of the song.
        const int64_t dur = c.src().durationMs();
        const int64_t left = dur > 0 ? static_cast<int64_t>(static_cast<double>(dur) - c.songMs()) : plan.fadeMs;
        Blend b;
        b.plan = plan;
        b.startFrame = written;
        b.frames = std::max<int64_t>(1, std::min(plan.fadeMs, std::max<int64_t>(left, 800)) * rate / 1000);
        b.fromKey = c.key();
        b.toKey = key;
        if (plan.style == "echo") {
            c.chain.fxEchoMs = plan.beatPeriod > 0.f ? plan.beatPeriod / 2.f : kEchoFallbackMs;
            c.chain.prepareFx();
        }
        blend = std::move(b);
        nextItem.reset();
        nextPlan.reset();
        addEvent(PlayerEvent::Type::Advanced, key);
    }

    void finishBlendLocked() {
        if (!incoming) {
            blend.reset();
            blendView.reset();
            return;
        }
        if (cur) bury(cur->take());
        incoming->chain.resetFx();
        incoming->startEase();
        cur = std::move(incoming);
        blend.reset();
        blendView.reset();
    }

    void mixLoop() {
        std::unique_lock<std::mutex> lk(lock);
        while (running) {
            step(lk);
            std::vector<PlayerEvent> fire = trackLocked();
            if (!fire.empty()) {
                lk.unlock();
                deliver(fire);
                lk.lock();
            }
        }
    }

    void deliver(const std::vector<PlayerEvent>& fire) {
        std::lock_guard<std::mutex> g(listenerLock);
        if (!listener) return;
        for (const auto& e : fire) listener(e);
    }

    /** What the speakers are playing now, and the events they've reached. */
    std::vector<PlayerEvent> trackLocked() {
        std::vector<PlayerEvent> fire;
        if (clearAsked.load(std::memory_order_acquire) || resync) return fire;
        int64_t played = consumed.load(std::memory_order_acquire);
        const auto now = Clock::now();
        if (played != lastConsumed) {
            lastConsumed = played;
            lastTake = now;
        }
        if (out && outRunning && outRate > 0) {
            // What the card took is still in its buffers, less what it has played since it last took any.
            const int64_t quietMs = std::chrono::duration_cast<milliseconds>(now - lastTake).count();
            const int64_t held = std::max<int64_t>(0, out->bufferedMs() - quietMs);
            played -= held * outRate / 1000;
        }
        while (!events.empty() && events.front().first <= played) {
            fire.push_back(std::move(events.front().second));
            events.pop_front();
        }
        playedFrame = played;
        while (marks.size() > 1 && marks[1].frame <= played) marks.pop_front();
        const Mark* m = nullptr;
        for (const auto& k : marks)
            if (k.frame >= played) {
                m = &k;
                break;
            }
        if (!m && !marks.empty()) m = &marks.back();
        if (m && outRate > 0) {
            const int64_t behind = std::max<int64_t>(0, m->frame - played);
            audibleKey = m->key;
            audiblePos = m->songMs - static_cast<double>(behind) * 1000.0 / outRate * m->speed;
            audibleDur = m->durationMs;
        }
        return fire;
    }

    /** One block of sound, or a short wait. */
    void step(std::unique_lock<std::mutex>& lk) {
        // A jump: wait for the card to drop what it had (straight away when it isn't running).
        if (clearAsked.load(std::memory_order_acquire)) {
            if (!config.manual && !outRunning) {
                ring.clear();
                clearAsked.store(false, std::memory_order_release);
            } else {
                cv.wait_for(lk, milliseconds(2));
                return;
            }
        }
        if (resync) {
            written = consumed.load(std::memory_order_acquire);
            resync = false;
        }
        if (external) {
            stepExternal(lk);
            return;
        }
        Lane* c = cur.get();
        if (!c || paused) {
            if (paused && c) stopOutput();
            // Nothing playing: let the card finish what it has, then rest it.
            if (!c && outRunning && ring.readable() == 0 && events.empty()) stopOutput();
            cv.wait_for(lk, milliseconds(c ? 20 : 5));
            return;
        }
        if (!c->ready()) {
            starved = true;
            cv.wait_for(lk, milliseconds(5));
            return;
        }
        if (c->src().failed()) {
            songOver(*c);
            return;
        }
        if (c->wantRate == 0) {
            if (config.manual)
                c->wantRate = config.manualRate > 0 ? config.manualRate : c->src().rate();
            else
                c->wantRate = config.outputRate > 0 ? config.outputRate : c->src().rate();
        }
        std::string err;
        switch (ensureOutput(c->wantRate, &err)) {
        case OutputState::Ready: break;
        case OutputState::Wait:
            cv.wait_for(lk, milliseconds(3));
            return;
        case OutputState::Failed:
            if (!failReported) {
                failReported = true;
                PlayerEvent e;
                e.type = PlayerEvent::Type::Error;
                e.key = c->key();
                e.message = err;
                events.emplace_back(consumed.load(), std::move(e));
            }
            return;
        }
        if (!paused) startOutput();
        cardRate.store(outRate, std::memory_order_relaxed);
        // Room in the ring for another block?
        const size_t target = std::max<size_t>(static_cast<size_t>(outRate) * 2 * config.bufferMs / 1000, kBlock * 4);
        if (ring.readable() + kBlock * 2 > std::min(target, ring.capacity())) {
            cv.wait_for(lk, milliseconds(config.manual ? 1 : 4));
            return;
        }
        const int outR = outRate;
        preload(*c);
        // Automix or a crossfade: time to start blending into the next song?
        if (nextPlan && !blend && nextItem && c->songMs() >= static_cast<double>(nextPlan->switchAt)) {
            const automix::Plan plan = *nextPlan;
            startBlend(*c, plan, outR);
        }
        float* a = mixA.data();
        std::fill(mixA.begin(), mixA.end(), 0.f);
        auto bury = [this](std::unique_ptr<Source> s) { this->bury(std::move(s)); };
        int got = c->render(a, kBlock, outR, sound, soundVersion, playback,
                            [this](int rate, int channels) -> std::unique_ptr<Source> {
                                return nextPlan ? nullptr : takeNextIfReady(rate, channels);
                            },
                            bury);
        if (!blend) c->easeRatio(got > 0 ? got : 0, outR);
        double songMs = c->songMs();
        double speed = c->speed();
        std::string key = c->key();
        int64_t dur = c->src().durationMs();
        bool exact = true;
        if (blend && incoming) {
            // The blend: both songs, with the style's volumes and effects.
            Blend& b = *blend;
            Lane& inc = *incoming;
            const float x0 = std::clamp(static_cast<float>(written - b.startFrame) / static_cast<float>(b.frames), 0.f, 1.f);
            const float x1 = std::clamp(static_cast<float>(written + kBlock - b.startFrame) / static_cast<float>(b.frames), 0.f, 1.f);
            automix::mixAt(b.plan.style, x0, b.mix);
            const float in0 = b.mix.inVol, out0 = b.mix.outVol;
            automix::mixAt(b.plan.style, x1, b.mix);
            const float in1 = b.mix.inVol, out1 = b.mix.outVol;
            c->chain.fxLowCut = b.mix.outLowCut;
            c->chain.fxHighpassHz = b.mix.outHighpassHz;
            c->chain.fxEchoSend = b.mix.outEchoSend;
            c->chain.fxDry = b.mix.outDry;
            inc.chain.fxLowCut = b.mix.inLowCut;
            std::fill(mixB.begin(), mixB.end(), 0.f);
            const int gotIn = inc.render(mixB.data(), kBlock, outR, sound, soundVersion, playback,
                                         [](int, int) -> std::unique_ptr<Source> { return nullptr; }, bury);
            for (int f = 0; f < kBlock; f++) {
                const float t = static_cast<float>(f) / kBlock;
                const float vo = out0 + (out1 - out0) * t;
                const float vi = in0 + (in1 - in0) * t;
                a[f * 2] = a[f * 2] * vo + mixB[f * 2] * vi;
                a[f * 2 + 1] = a[f * 2 + 1] * vo + mixB[f * 2 + 1] * vi;
            }
            got = kBlock;
            exact = false;
            songMs = inc.songMs();
            key = inc.key();
            dur = inc.src().durationMs();
            BlendState v;
            v.fromKey = b.fromKey;
            v.toKey = b.toKey;
            v.progress = x1;
            v.style = b.plan.style;
            v.beatMatched = b.plan.beatMatched();
            v.fadeMs = b.plan.fadeMs;
            v.automix = b.plan.automix;
            v.beatMs = b.plan.beatPeriod;
            v.ratio = b.plan.ratio;
            blendView = v;
            if (x1 >= 1.f || gotIn < 0) finishBlendLocked();
        } else if (got < 0) {
            songOver(*c);
            return;
        } else if (got == 0) {
            starved = true;
            cv.wait_for(lk, milliseconds(3));
            return;
        }
        starved = false;
        const int frames = got;
        if (cur && cur->altered) exact = false;
        if (incoming && incoming->altered) exact = false;
        if (!exact) {
            // Two songs can add up past full scale: a gentle safety clip.
            for (int i = 0; i < frames * 2; i++) {
                const float v = a[i];
                if (v > 0.98f)
                    a[i] = 0.98f + 0.02f * std::tanh((v - 0.98f) / 0.02f);
                else if (v < -0.98f)
                    a[i] = -0.98f - 0.02f * std::tanh((-v - 0.98f) / 0.02f);
            }
        }
        ring.write(a, static_cast<size_t>(frames) * 2);
        for (int i = 0; i < frames; i++)
            history[static_cast<size_t>((written + i) % kHistory)] = (a[i * 2] + a[i * 2 + 1]) * 0.5f;
        written += frames;
        marks.push_back(Mark{written, key, songMs, dur, speed});
        while (marks.size() > 400) marks.pop_front();
        info = describe(cur ? *cur : *c);
    }

    /** One block from the external source, at whatever rate the output already runs at (48 kHz when none is open). */
    void stepExternal(std::unique_lock<std::mutex>& lk) {
        int want = outRate > 0 ? openedFor : 0;
        if (config.manual)
            want = outRate > 0 ? outRate : (config.manualRate > 0 ? config.manualRate : 48000);
        else if (want == 0 || (out && out->deviceLost()))
            want = config.outputRate > 0 ? config.outputRate : 48000;
        std::string err;
        switch (ensureOutput(want, &err)) {
        case OutputState::Ready: break;
        case OutputState::Wait:
            cv.wait_for(lk, milliseconds(3));
            return;
        case OutputState::Failed:
            cv.wait_for(lk, milliseconds(50));
            return;
        }
        startOutput();
        cardRate.store(outRate, std::memory_order_relaxed);
        const size_t target = std::max<size_t>(static_cast<size_t>(outRate) * 2 * kExternalAheadMs / 1000, kBlock * 4);
        if (ring.readable() + kBlock * 2 > std::min(target, ring.capacity())) {
            cv.wait_for(lk, milliseconds(config.manual ? 1 : 2));
            return;
        }
        const int rate = outRate;
        const int gen = externalGen;
        External render = external;
        float* a = mixA.data();
        externalBusy = true;
        lk.unlock();
        render(a, kBlock, rate);
        lk.lock();
        externalBusy = false;
        cv.notify_all();
        if (gen != externalGen || clearAsked.load(std::memory_order_acquire)) return;
        ring.write(a, static_cast<size_t>(kBlock) * 2);
        for (int i = 0; i < kBlock; i++)
            history[static_cast<size_t>((written + i) % kHistory)] = (a[i * 2] + a[i * 2 + 1]) * 0.5f;
        written += kBlock;
    }

    /** The song in c is over and nothing followed in the same lane. */
    void songOver(Lane& c) {
        const std::string err = c.src().error();
        if (!err.empty()) addEvent(PlayerEvent::Type::Error, c.key(), err);
        auto next = takeNext(0);
        bury(c.take());
        cur.reset();
        if (next) {
            const std::string key = next->key();
            nextItem.reset();
            nextPlan.reset();
            cur = std::make_unique<Lane>(std::move(next));
            addEvent(PlayerEvent::Type::Advanced, key);
        } else {
            paused = true;
            addEvent(PlayerEvent::Type::Ended, {});
        }
    }

    std::string describe(const Lane& c) const {
        if (!c.src().opened()) return {};
        const SourceFormat& f = c.src().format();
        const std::string src = f.label();
        std::string path;
        if (outRate != f.rate)
            path = "resampled to " + khz(outRate);
        else if (!c.altered && volume >= 0.999f)
            path = "untouched at " + khz(outRate);
        else
            path = khz(outRate) + " float";
        return src + " \xE2\x86\x92 " + path;
    }

    void reapLoop() {
        std::unique_lock<std::mutex> lk(lock);
        while (true) {
            deadCv.wait(lk, [&] { return !running || !dead.empty(); });
            auto batch = std::move(dead);
            dead.clear();
            lk.unlock();
            batch.clear();  // joins their threads
            lk.lock();
            if (!running && dead.empty()) break;
        }
    }
};

Player::Player(const Config& config) : impl_(std::make_unique<Impl>(config)) {}

Player::~Player() = default;

void Player::setListener(Listener listener) {
    std::lock_guard<std::mutex> g(impl_->listenerLock);
    impl_->listener = std::move(listener);
}

void Player::play(PlayerItem item, int64_t startMs, bool autoPlay) {
    Impl& m = *impl_;
    std::lock_guard<std::mutex> g(m.lock);
    m.buryAllLocked();
    m.audibleKey = item.key;
    m.audiblePos = static_cast<double>(startMs);
    m.audibleDur = item.durationMs;
    m.cur = std::make_unique<Lane>(std::make_unique<Source>(std::move(item), startMs));
    m.events.clear();
    m.flushLocked();
    m.paused = !autoPlay;
    m.failReported = false;
    if (autoPlay)
        m.startOutput();
    else
        m.stopOutput();
    m.cv.notify_all();
}

void Player::setNext(std::optional<PlayerItem> item, std::optional<automix::Plan> plan) {
    Impl& m = *impl_;
    std::lock_guard<std::mutex> g(m.lock);
    const bool same = (m.nextItem && item && m.nextItem->key == item->key) || (!m.nextItem && !item);
    if (same) {
        const int64_t was = m.nextPlan ? m.nextPlan->nextStart : 0;
        const int64_t now = plan ? plan->nextStart : 0;
        if (was != now) m.bury(std::move(m.nextSrc));
        m.nextPlan = std::move(plan);
        if (item) m.nextItem = std::move(item);
        return;
    }
    m.bury(std::move(m.nextSrc));
    m.nextItem = std::move(item);
    m.nextPlan = std::move(plan);
}

void Player::pause() {
    Impl& m = *impl_;
    std::lock_guard<std::mutex> g(m.lock);
    m.paused = true;
    m.stopOutput();
}

void Player::resume() {
    Impl& m = *impl_;
    std::lock_guard<std::mutex> g(m.lock);
    if (!m.cur) return;
    m.paused = false;
    m.startOutput();
    m.cv.notify_all();
}

void Player::seek(int64_t ms) {
    Impl& m = *impl_;
    std::lock_guard<std::mutex> g(m.lock);
    // Seeking in the middle of a blend ends it: the song you're on plays on its own.
    if (m.blend) m.finishBlendLocked();
    if (!m.cur) return;
    m.cur->src().seek(ms);
    m.cur->reset();
    m.flushLocked();
    m.events.clear();
    m.audiblePos = static_cast<double>(std::max<int64_t>(0, ms));
    m.cv.notify_all();
}

void Player::stop() {
    Impl& m = *impl_;
    std::lock_guard<std::mutex> g(m.lock);
    m.buryAllLocked();
    m.paused = true;
    m.stopOutput();
    m.flushLocked();
    m.events.clear();
    m.audibleKey.clear();
    m.audiblePos = 0;
    m.audibleDur = 0;
    m.cv.notify_all();
}

void Player::setVolume(float volume) {
    std::lock_guard<std::mutex> g(impl_->lock);
    impl_->volume = std::clamp(volume, 0.f, 1.f);
    impl_->volumeTarget.store(impl_->volume * impl_->volume, std::memory_order_relaxed);
}

void Player::setSound(const SoundSettings& sound) {
    std::lock_guard<std::mutex> g(impl_->lock);
    impl_->sound = sound;
    impl_->soundVersion++;
}

void Player::setPlayback(float speed, float pitch, bool skipSilence) {
    std::lock_guard<std::mutex> g(impl_->lock);
    impl_->playback.speed = speed;
    impl_->playback.pitch = pitch;
    impl_->playback.skipSilence = skipSilence;
}

void Player::setVocals(float level) {
    std::lock_guard<std::mutex> g(impl_->lock);
    impl_->playback.vocals = std::clamp(level, 0.f, 1.f);
}

void Player::endBlend() {
    std::lock_guard<std::mutex> g(impl_->lock);
    if (impl_->blend) impl_->finishBlendLocked();
}

PlayerStatus Player::status() const {
    const Impl& m = *impl_;
    std::lock_guard<std::mutex> g(m.lock);
    PlayerStatus s;
    s.key = m.audibleKey;
    s.positionMs = std::max<int64_t>(0, static_cast<int64_t>(m.audiblePos));
    s.durationMs = m.audibleDur;
    s.playing = !m.paused && m.cur != nullptr;
    s.buffering = s.playing && (m.starved || !m.cur->src().opened());
    s.blend = m.blendView;
    const Lane* l = m.incoming ? m.incoming.get() : m.cur.get();
    if (l && l->src().opened()) s.format = l->src().format().label();
    s.output = m.info;
    return s;
}

bool Player::isPlaying() const {
    std::lock_guard<std::mutex> g(impl_->lock);
    return !impl_->paused && impl_->cur != nullptr;
}

int64_t Player::positionMs() const {
    std::lock_guard<std::mutex> g(impl_->lock);
    return std::max<int64_t>(0, static_cast<int64_t>(impl_->audiblePos));
}

std::vector<float> Player::spectrum(int bands) const {
    const Impl& m = *impl_;
    constexpr int N = 1024;
    constexpr double kPi = 3.14159265358979323846;
    std::vector<float> out(static_cast<size_t>(std::clamp(bands, 1, 128)), 0.f);
    std::vector<double> re(N), im(N, 0.0);
    int rate = 0;
    {
        std::lock_guard<std::mutex> g(m.lock);
        rate = m.outRate;
        if (m.paused || !m.cur || rate <= 0) return out;
        // The window that ends where the speakers are now.
        const int64_t end = std::min(m.playedFrame, m.written);
        if (end < N) return out;
        for (int i = 0; i < N; i++) {
            const double w = 0.5 - 0.5 * std::cos(2 * kPi * i / (N - 1));  // Hann
            re[i] = m.history[static_cast<size_t>((end - N + i) % Impl::kHistory)] * w;
        }
    }
    // In-place radix-2 FFT.
    for (int i = 1, j = 0; i < N; i++) {
        int bit = N >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(re[i], re[j]), std::swap(im[i], im[j]);
    }
    for (int len = 2; len <= N; len <<= 1) {
        const double a = -2 * kPi / len;
        for (int i = 0; i < N; i += len)
            for (int k = 0; k < len / 2; k++) {
                const double cr = std::cos(a * k), ci = std::sin(a * k);
                const double xr = re[i + k + len / 2] * cr - im[i + k + len / 2] * ci;
                const double xi = re[i + k + len / 2] * ci + im[i + k + len / 2] * cr;
                re[i + k + len / 2] = re[i + k] - xr, im[i + k + len / 2] = im[i + k] - xi;
                re[i + k] += xr, im[i + k] += xi;
            }
    }
    // Bands spaced evenly in pitch from 40 Hz to 16 kHz; each the loudest bin in it, in dB, tilted up 3 dB an octave
    // (music has most of its energy low down). Shown against the loudest band of this moment, so the
    // shape always shows; near silence shows nothing.
    const int n = static_cast<int>(out.size());
    std::vector<double> db(static_cast<size_t>(n));
    double top = -200;
    for (int b = 0; b < n; b++) {
        const double f0 = 40.0 * std::pow(400.0, static_cast<double>(b) / n);
        const double f1 = 40.0 * std::pow(400.0, static_cast<double>(b + 1) / n);
        int k0 = std::max(1, static_cast<int>(f0 * N / rate)), k1 = std::max(k0 + 1, static_cast<int>(f1 * N / rate));
        k1 = std::min(k1, N / 2);
        double peak = 0;
        for (int k = k0; k < k1; k++) peak = std::max(peak, std::hypot(re[k], im[k]));
        db[b] = 20 * std::log10(peak / (N / 4.0) + 1e-9) + 3.0 * std::log2(std::sqrt(f0 * f1) / 1000.0);
        top = std::max(top, db[b]);
    }
    if (top < -60) return out;
    // The top 24 dB, squared so the loud bands stand out from the rest.
    const double floor = top - 24.0;
    const double gain = std::clamp((top + 60.0) / 40.0, 0.0, 1.0);  // quiet passages draw shorter
    for (int b = 0; b < n; b++) {
        const double v = std::clamp((db[b] - floor) / 24.0, 0.0, 1.0);
        out[b] = static_cast<float>(v * v * gain);
    }
    return out;
}

std::vector<float> Player::levels(int bands) const {
    const Impl& m = *impl_;
    constexpr int N = 1024;
    constexpr double kPi = 3.14159265358979323846;
    std::vector<float> out(static_cast<size_t>(std::clamp(bands, 1, 128)), 0.f);
    std::vector<double> re(N), im(N, 0.0);
    int rate = 0;
    {
        std::lock_guard<std::mutex> g(m.lock);
        rate = m.outRate / 2;
        if (m.paused || !m.cur || rate <= 0) return out;
        // Every other frame of the window that ends where the speakers are now (the phone app's half rate).
        const int64_t end = std::min(m.playedFrame, m.written);
        if (end < 2 * N) return out;
        for (int i = 0; i < N; i++) {
            const double w = 0.5 - 0.5 * std::cos(2 * kPi * i / (N - 1));  // Hann
            re[i] = m.history[static_cast<size_t>((end - 2 * N + 2 * i) % Impl::kHistory)] * w;
        }
    }
    for (int i = 1, j = 0; i < N; i++) {
        int bit = N >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(re[i], re[j]), std::swap(im[i], im[j]);
    }
    for (int len = 2; len <= N; len <<= 1) {
        const double a = -2 * kPi / len;
        for (int i = 0; i < N; i += len)
            for (int k = 0; k < len / 2; k++) {
                const double cr = std::cos(a * k), ci = std::sin(a * k);
                const double xr = re[i + k + len / 2] * cr - im[i + k + len / 2] * ci;
                const double xi = re[i + k + len / 2] * ci + im[i + k + len / 2] * cr;
                re[i + k + len / 2] = re[i + k] - xr, im[i + k + len / 2] = im[i + k] - xi;
                re[i + k] += xr, im[i + k] += xi;
            }
    }
    // Bands evenly spaced in pitch, each the loudest bin in it (low bands one bin each, where the bins are wider).
    const int n = static_cast<int>(out.size());
    const double binHz = static_cast<double>(rate) / N;
    const double fMin = 45.0, fMax = std::min(10000.0, rate / 2.0 * 0.95);
    int lo = std::max(1, static_cast<int>(fMin / binHz));
    for (int b = 0; b < n; b++) {
        const double fHi = fMin * std::pow(fMax / fMin, static_cast<double>(b + 1) / n);
        const int hi = std::clamp(static_cast<int>(fHi / binHz), lo + 1, N / 2);
        double peak = 0;
        for (int k = lo; k < hi; k++) peak = std::max(peak, re[k] * re[k] + im[k] * im[k]);
        const double db = 20 * std::log10(std::sqrt(peak) / (N / 4.0) + 1e-6);
        out[b] = static_cast<float>(std::clamp((db + 52) / 46, 0.0, 1.0));
        lo = std::min(hi, N / 2 - 1);
    }
    return out;
}

void Player::setExternal(External render) {
    Impl& m = *impl_;
    std::unique_lock<std::mutex> g(m.lock);
    // The old source may be making a block right now: it's done with before it goes.
    m.cv.wait(g, [&] { return !m.externalBusy; });
    m.external = std::move(render);
    m.externalGen++;
    m.flushLocked();
    if (!m.external && (m.paused || !m.cur)) m.stopOutput();
    m.cv.notify_all();
}

int Player::outputRate() const {
    std::lock_guard<std::mutex> g(impl_->lock);
    return impl_->outRate;
}

int Player::pull(float* out, int frames) {
    if (!impl_->config.manual) return 0;
    return impl_->take(out, frames);
}

} // namespace sonica
