// The video player on libmpv. mpv reads the file through the app's own HTTP (a "fsv://" stream protocol backed
// by ByteStream), so on phones every byte goes through the platform's network stack. The server's track
// numbers are matched to mpv's tracks once the file is open and before anything is decoded (the on_preloaded
// hook), so the right audio and subtitles play from the first frame.
//
// Threads: commands come from any thread; one thread reads mpv's events (and every quarter second checks
// progress, the end, and intros to skip); another sends reports to the server, in order. mpv is never called
// with the lock held: mpv can be waiting for the event thread (a hook), which may be waiting for the lock.
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <clocale>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <thread>

#include "finstack/error.hpp"
#include "finstack/log.hpp"
#include "finstack/video.hpp"

#ifdef FINSTACK_HAS_MPV
#include <mpv/client.h>
#include <mpv/stream_cb.h>
#endif

namespace finstack {

namespace {

constexpr const char* kTag = "video";

double numberOr(const Json& j, const char* key, double fallback) {
    const auto it = j.find(key);
    return it != j.end() && it->is_number() ? it->get<double>() : fallback;
}

bool flagOr(const Json& j, const char* key, bool fallback) {
    const auto it = j.find(key);
    return it != j.end() && it->is_boolean() ? it->get<bool>() : fallback;
}

std::string textOr(const Json& j, const char* key, const std::string& fallback) {
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : fallback;
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

const MediaStream* streamAt(const MediaSource& source, MediaStream::Kind kind, int index) {
    for (const auto& s : source.streams)
        if (s.kind == kind && s.index == index) return &s;
    return nullptr;
}

} // namespace

// ---------------------------------------------------------------- settings and track choice

VideoSettings VideoSettings::fromJson(const Json& j) {
    VideoSettings s;
    if (!j.is_object()) return s;
    s.maxBitrate = std::max<int64_t>(0, static_cast<int64_t>(numberOr(j, "maxBitrate", 0)));
    s.audioLanguage = textOr(j, "audioLanguage", "");
    s.subtitleMode = textOr(j, "subtitleMode", "default");
    if (s.subtitleMode != "always" && s.subtitleMode != "forced" && s.subtitleMode != "off")
        s.subtitleMode = "default";
    s.subtitleLanguage = textOr(j, "subtitleLanguage", "");
    s.subtitleScale = std::clamp(numberOr(j, "subtitleScale", 1.0), 0.5, 3.0);
    s.skipIntro = textOr(j, "skipIntro", "ask");
    if (s.skipIntro != "auto" && s.skipIntro != "off") s.skipIntro = "ask";
    s.autoplayNext = flagOr(j, "autoplayNext", true);
    s.hardwareDecoding = flagOr(j, "hardwareDecoding", true);
    return s;
}

Json VideoSettings::toJson() const {
    return Json{{"maxBitrate", maxBitrate},
                {"audioLanguage", audioLanguage},
                {"subtitleMode", subtitleMode},
                {"subtitleLanguage", subtitleLanguage},
                {"subtitleScale", subtitleScale},
                {"skipIntro", skipIntro},
                {"autoplayNext", autoplayNext},
                {"hardwareDecoding", hardwareDecoding}};
}

TrackChoice chooseTracks(const MediaSource& source, const VideoSettings& settings, int requestedAudio,
                         int requestedSubtitle) {
    using Kind = MediaStream::Kind;
    TrackChoice c;
    // Audio: as asked, else the preferred language, else the file's default, else the first.
    if (requestedAudio >= 0 && streamAt(source, Kind::Audio, requestedAudio)) {
        c.audio = requestedAudio;
    } else {
        const std::string want = lower(settings.audioLanguage);
        if (!want.empty())
            for (const auto& s : source.streams)
                if (s.kind == Kind::Audio && lower(s.language) == want) {
                    c.audio = s.index;
                    break;
                }
        if (c.audio < 0 && streamAt(source, Kind::Audio, source.defaultAudioIndex)) c.audio = source.defaultAudioIndex;
        if (c.audio < 0)
            for (const auto& s : source.streams)
                if (s.kind == Kind::Audio) {
                    c.audio = s.index;
                    break;
                }
    }
    const MediaStream* audio = streamAt(source, Kind::Audio, c.audio);
    const std::string audioLanguage = audio ? lower(audio->language) : std::string();

    // Subtitles.
    if (requestedSubtitle == -2) return c;
    if (requestedSubtitle >= 0 && streamAt(source, Kind::Subtitle, requestedSubtitle)) {
        c.subtitle = requestedSubtitle;
        return c;
    }
    const std::string& mode = settings.subtitleMode;
    if (mode == "off") return c;
    if (mode == "default") {
        if (streamAt(source, Kind::Subtitle, source.defaultSubtitleIndex)) c.subtitle = source.defaultSubtitleIndex;
        return c;
    }
    if (mode == "forced") {
        // Signs and foreign lines in the audio's language; else any forced track.
        for (int pass = 0; pass < 2 && c.subtitle < 0; pass++)
            for (const auto& s : source.streams)
                if (s.kind == Kind::Subtitle && s.isForced && (pass == 1 || lower(s.language) == audioLanguage)) {
                    c.subtitle = s.index;
                    break;
                }
        return c;
    }
    // "always": the subtitle language (else the audio's), full rather than forced, the default flag first.
    const std::string want = settings.subtitleLanguage.empty() ? audioLanguage : lower(settings.subtitleLanguage);
    int best = -1, bestScore = -1;
    for (const auto& s : source.streams) {
        if (s.kind != Kind::Subtitle) continue;
        int score = 0;
        if (!want.empty() && lower(s.language) == want) score += 4;
        if (!s.isForced) score += 2;
        if (s.isDefault) score += 1;
        if (score > bestScore) {
            best = s.index;
            bestScore = score;
        }
    }
    c.subtitle = best;
    return c;
}

#ifdef FINSTACK_HAS_MPV

namespace {

using Clock = std::chrono::steady_clock;

// What's observed, by reply id.
enum Prop : uint64_t {
    kPause = 1,
    kCachePause,
    kSeeking,
    kEof,
    kTime,
    kDuration,
    kCacheTime,
    kWidth,
    kHeight,
    kAid,
    kSid,
    kHwdec,
    kVideoCodec,
};

Json fromNode(const mpv_node& n) {
    switch (n.format) {
    case MPV_FORMAT_STRING: return n.u.string ? Json(n.u.string) : Json();
    case MPV_FORMAT_FLAG: return Json(n.u.flag != 0);
    case MPV_FORMAT_INT64: return Json(n.u.int64);
    case MPV_FORMAT_DOUBLE: return Json(n.u.double_);
    case MPV_FORMAT_NODE_ARRAY: {
        Json a = Json::array();
        for (int i = 0; i < n.u.list->num; i++) a.push_back(fromNode(n.u.list->values[i]));
        return a;
    }
    case MPV_FORMAT_NODE_MAP: {
        Json o = Json::object();
        for (int i = 0; i < n.u.list->num; i++) o[n.u.list->keys[i]] = fromNode(n.u.list->values[i]);
        return o;
    }
    default: return Json();
    }
}

std::string seconds(int64_t ms) {
    char b[48];
    std::snprintf(b, sizeof b, "%.3f", static_cast<double>(ms) / 1000.0);
    return b;
}

// ---- the fsv:// protocol: mpv's reads, through ByteStream

int64_t streamRead(void* cookie, char* buf, uint64_t n) {
    const long long r = static_cast<ByteStream*>(cookie)->read(buf, static_cast<size_t>(n));
    return r < 0 ? -1 : r;
}

int64_t streamSeek(void* cookie, int64_t offset) {
    return static_cast<ByteStream*>(cookie)->seek(offset) ? offset : static_cast<int64_t>(MPV_ERROR_GENERIC);
}

int64_t streamSize(void* cookie) {
    const long long size = static_cast<ByteStream*>(cookie)->size();
    return size >= 0 ? static_cast<int64_t>(size) : static_cast<int64_t>(MPV_ERROR_UNSUPPORTED);
}

void streamClose(void* cookie) { delete static_cast<ByteStream*>(cookie); }

void streamCancel(void* cookie) { static_cast<ByteStream*>(cookie)->cancel(); }

bool skippable(const std::string& type) { return type == "Intro" || type == "Recap"; }

} // namespace

struct VideoPlayer::Impl {
    struct Session {
        uint64_t gen = 0;
        std::string accountId;
        MediaItem item;
        PlaybackInfo info;
        int audio = -1;
        int subtitle = -1;
        int64_t startMs = 0;  // where it was asked to start: the position until the file is open
        int64_t entryId = 0;  // mpv's playlist entry for it
        std::optional<MediaItem> next;
        bool nextKnown = false;
        bool started = false;  // the server was told it started
        bool stopped = false;  // ... and that it stopped
        std::string error;
        std::set<int64_t> autoSkipped;  // segments (by start) already skipped
    };

    VideoHost host;
    VideoOptions opts;
    mpv_handle* mpv = nullptr;

    mutable std::mutex m;
    VideoSettings settings;
    std::optional<Session> s;
    uint64_t gen = 0;
    // As mpv last said.
    bool loaded = false, paused = false, cachePause = false, seeking = false, eof = false;
    double timePos = 0, duration = 0, cacheTime = 0;
    int64_t width = 0, height = 0;
    std::string aid, sid, hwdec, videoCodec;
    // Our own.
    double speed = 1;
    int64_t subtitleDelayMs = 0;
    std::string fit = "fit";
    bool reportedPaused = false;
    bool seekPending = false;
    Clock::time_point lastProgress;
    std::string lastEmitted;
    int64_t window = 0;
    int windowWidth = 0, windowHeight = 0;

    // fsv:// addresses → what they read.
    std::mutex streamsMutex;
    std::map<std::string, std::pair<std::string, Headers>> streams;
    uint64_t nextStream = 1;

    // Reports, in order, off the event thread.
    std::mutex jobsMutex;
    std::condition_variable jobsCv;
    std::deque<std::function<void()>> jobs;
    bool jobsStop = false;

    std::atomic<bool> quitting{false};
    std::thread eventThread;
    std::thread jobThread;

    Impl(VideoHost h, VideoOptions o) : host(std::move(h)), opts(std::move(o)) {
        // mpv refuses to start unless numbers are formatted the C way.
        std::setlocale(LC_NUMERIC, "C");
        mpv = mpv_create();
        if (!mpv) throw Error(ErrorCode::Internal, "The video player couldn't start");
        const bool hasConfig = !opts.configDir.empty();
        option("config", hasConfig ? "yes" : "no");
        if (hasConfig) {
            // Only fonts live there: subfont.ttf is libass's fallback, and the folder's fonts are loaded too.
            option("config-dir", opts.configDir);
            option("sub-fonts-dir", opts.configDir);
            option("osd-fonts-dir", opts.configDir);
        }
        option("terminal", "no");
        option("idle", "yes");
        option("keep-open", "yes");  // the end leaves the last frame up; eof-reached says it ended
        option("input-default-bindings", "no");
        option("input-vo-keyboard", "no");
        option("osd-level", "0");
        option("load-scripts", "no");
        option("ytdl", "no");
        option("sub-auto", "no");
        option("audio-file-auto", "no");
        option("cache", "yes");  // reads go through the app's HTTP: always read ahead
        option("demuxer-max-bytes", "64MiB");
        option("demuxer-max-back-bytes", "32MiB");
        option("vo", "null");  // until there's somewhere to draw
#ifdef __ANDROID__
        option("gpu-context", "android");
        option("opengl-es", "yes");
        option("ao", opts.audioOutput == "null" ? "null" : "audiotrack,opensles");
#else
        if (opts.audioOutput == "null") option("ao", "null");
#endif
        applySettings(settings, true);
        if (mpv_initialize(mpv) < 0) {
            mpv_terminate_destroy(mpv);
            throw Error(ErrorCode::Internal, "The video player couldn't start");
        }
        mpv_request_log_messages(mpv, "warn");
        mpv_stream_cb_add_ro(mpv, "fsv", this, &Impl::openStream);
        mpv_observe_property(mpv, kPause, "pause", MPV_FORMAT_FLAG);
        mpv_observe_property(mpv, kCachePause, "paused-for-cache", MPV_FORMAT_FLAG);
        mpv_observe_property(mpv, kSeeking, "seeking", MPV_FORMAT_FLAG);
        mpv_observe_property(mpv, kEof, "eof-reached", MPV_FORMAT_FLAG);
        mpv_observe_property(mpv, kTime, "time-pos", MPV_FORMAT_DOUBLE);
        mpv_observe_property(mpv, kDuration, "duration", MPV_FORMAT_DOUBLE);
        mpv_observe_property(mpv, kCacheTime, "demuxer-cache-time", MPV_FORMAT_DOUBLE);
        mpv_observe_property(mpv, kWidth, "width", MPV_FORMAT_INT64);
        mpv_observe_property(mpv, kHeight, "height", MPV_FORMAT_INT64);
        mpv_observe_property(mpv, kAid, "aid", MPV_FORMAT_STRING);
        mpv_observe_property(mpv, kSid, "sid", MPV_FORMAT_STRING);
        mpv_observe_property(mpv, kHwdec, "hwdec-current", MPV_FORMAT_STRING);
        mpv_observe_property(mpv, kVideoCodec, "video-codec", MPV_FORMAT_STRING);
        mpv_hook_add(mpv, 0, "on_preloaded", 0);
        jobThread = std::thread([this] { jobLoop(); });
        eventThread = std::thread([this] { eventLoop(); });
    }

    ~Impl() {
        quitting = true;
        mpv_wakeup(mpv);
        if (eventThread.joinable()) eventThread.join();
        {
            std::lock_guard<std::mutex> g(m);
            stopSessionLocked();
        }
        mpv_terminate_destroy(mpv);
        {
            std::lock_guard<std::mutex> g(jobsMutex);
            jobsStop = true;
        }
        jobsCv.notify_all();
        if (jobThread.joinable()) jobThread.join();
    }

    // ---------------------------------------------------------------- talking to mpv (never with m held)

    void option(const char* name, const std::string& value) {
        if (const int e = mpv_set_option_string(mpv, name, value.c_str()); e < 0)
            log::debug(kTag, std::string("mpv option ") + name + ": " + mpv_error_string(e));
    }

    void property(const char* name, const std::string& value) {
        if (const int e = mpv_set_property_string(mpv, name, value.c_str()); e < 0)
            log::debug(kTag, std::string("mpv property ") + name + "=" + value + ": " + mpv_error_string(e));
    }

    int command(std::initializer_list<const char*> args) {
        std::vector<const char*> v(args);
        v.push_back(nullptr);
        const int e = mpv_command(mpv, v.data());
        if (e < 0) log::debug(kTag, std::string("mpv ") + v[0] + ": " + mpv_error_string(e));
        return e;
    }

    Json node(const char* name) {
        mpv_node n;
        if (mpv_get_property(mpv, name, MPV_FORMAT_NODE, &n) < 0) return Json();
        Json j = fromNode(n);
        mpv_free_node_contents(&n);
        return j;
    }

    void applySettings(const VideoSettings& st, bool asOptions) {
        auto set = [&](const char* name, const std::string& value) {
            if (asOptions)
                option(name, value);
            else
                property(name, value);
        };
#ifdef __ANDROID__
        set("hwdec", st.hardwareDecoding ? "mediacodec-copy" : "no");
#else
        set("hwdec", st.hardwareDecoding ? "auto-safe" : "no");
#endif
        char scale[32];
        std::snprintf(scale, sizeof scale, "%.2f", st.subtitleScale);
        set("sub-scale", scale);
    }

    // ---------------------------------------------------------------- the fsv:// protocol

    std::string streamUri(const std::string& url, const Headers& headers) {
        std::lock_guard<std::mutex> g(streamsMutex);
        for (const auto& [uri, target] : streams)
            if (target.first == url) return uri;
        const std::string uri = "fsv://" + std::to_string(nextStream++);
        streams[uri] = {url, headers};
        return uri;
    }

    std::optional<std::pair<std::string, Headers>> streamTarget(const std::string& uri) {
        std::lock_guard<std::mutex> g(streamsMutex);
        const auto it = streams.find(uri);
        if (it == streams.end()) return std::nullopt;
        return it->second;
    }

    static int openStream(void* user, char* uri, mpv_stream_cb_info* info) {
        auto* self = static_cast<Impl*>(user);
        const auto target = self->streamTarget(uri);
        if (!target) return MPV_ERROR_LOADING_FAILED;
        std::unique_ptr<ByteStream> stream;
        try {
            stream = self->host.openStream(target->first, target->second);
        } catch (const std::exception& e) {
            log::warn(kTag, std::string("Couldn't open the file: ") + e.what());
            return MPV_ERROR_LOADING_FAILED;
        }
        if (!stream || !stream->open()) {
            log::warn(kTag, "Couldn't open the file: " + (stream ? stream->error() : std::string("no reader")));
            return MPV_ERROR_LOADING_FAILED;
        }
        info->cookie = stream.release();
        info->read_fn = streamRead;
        info->seek_fn = streamSeek;
        info->size_fn = streamSize;
        info->close_fn = streamClose;
        info->cancel_fn = streamCancel;
        return 0;
    }

    // ---------------------------------------------------------------- reports

    void queue(std::function<void()> job) {
        {
            std::lock_guard<std::mutex> g(jobsMutex);
            jobs.push_back(std::move(job));
        }
        jobsCv.notify_one();
    }

    void jobLoop() {
        std::unique_lock<std::mutex> lk(jobsMutex);
        for (;;) {
            jobsCv.wait(lk, [&] { return jobsStop || !jobs.empty(); });
            if (jobs.empty()) return;  // stopping, and nothing left to send
            auto job = std::move(jobs.front());
            jobs.pop_front();
            lk.unlock();
            job();
            lk.lock();
        }
    }

    void reportLocked(PlaybackReport::Event event, int64_t positionMs) {
        if (!s || !host.report) return;
        PlaybackReport r;
        r.event = event;
        r.itemId = s->info.itemId;
        r.mediaSourceId = s->info.mediaSourceId;
        r.playSessionId = s->info.playSessionId;
        r.method = s->info.method;
        r.positionMs = std::max<int64_t>(0, positionMs);
        r.paused = paused;
        r.audioIndex = s->audio;
        r.subtitleIndex = s->subtitle;
        const std::string accountId = s->accountId;
        queue([this, accountId, r] {
            try {
                host.report(accountId, r);
            } catch (const std::exception& e) {
                log::warn(kTag, std::string("Couldn't tell the server: ") + e.what());
            }
        });
    }

    void stopSessionLocked() {
        if (s && s->started && !s->stopped) {
            reportLocked(PlaybackReport::Event::Stop, positionLocked());
            s->stopped = true;
        }
    }

    // ---------------------------------------------------------------- where it is

    int64_t positionLocked() const {
        if (!s) return 0;
        if (!loaded) return s->startMs;
        return s->info.streamStartMs + static_cast<int64_t>(std::llround(timePos * 1000));
    }

    int64_t durationLocked() const {
        if (!s) return 0;
        if (s->info.runtimeMs > 0) return s->info.runtimeMs;
        if (s->item.runtimeMs > 0) return s->item.runtimeMs;
        return s->info.streamStartMs + static_cast<int64_t>(std::llround(duration * 1000));
    }

    const MediaSegment* segmentLocked(int64_t positionMs) const {
        if (!s) return nullptr;
        for (const auto& seg : s->info.segments)
            if (positionMs >= seg.startMs && positionMs < seg.endMs) return &seg;
        return nullptr;
    }

    // ---------------------------------------------------------------- the state screens draw

    static Json lightItem(const MediaItem& item) {
        Json j = toJson(item);
        for (const char* heavy : {"people", "mediaSources", "chapters", "trailerUrls", "studios", "overview", "tagline"})
            j.erase(heavy);
        return j;
    }

    Json stateLocked() const {
        if (!s) return Json{{"active", false}, {"playing", false}};
        const int64_t pos = positionLocked();
        const bool failed = !s->error.empty();
        Json audio = Json::array(), subtitles = Json::array();
        for (const auto& st : s->info.source.streams) {
            const std::string title = !st.displayTitle.empty() ? st.displayTitle
                                      : !st.title.empty()      ? st.title
                                      : !st.language.empty()   ? st.language
                                                               : std::to_string(st.index);
            if (st.kind == MediaStream::Kind::Audio)
                audio.push_back(Json{{"index", st.index},
                                     {"title", title},
                                     {"language", st.language},
                                     {"codec", st.codec},
                                     {"channels", st.channels},
                                     {"default", st.isDefault}});
            else if (st.kind == MediaStream::Kind::Subtitle)
                subtitles.push_back(Json{{"index", st.index},
                                         {"title", title},
                                         {"language", st.language},
                                         {"codec", st.codec},
                                         {"forced", st.isForced},
                                         {"default", st.isDefault},
                                         {"external", st.isExternal},
                                         {"hearingImpaired", st.isHearingImpaired}});
        }
        Json chapters = Json::array();
        for (const auto& c : s->item.chapters) chapters.push_back(Json{{"startMs", c.startMs}, {"name", c.name}});
        Json segments = Json::array();
        for (const auto& seg : s->info.segments) segments.push_back(toJson(seg));
        Json segment = nullptr;
        if (const MediaSegment* seg = segmentLocked(pos); seg && !s->autoSkipped.count(seg->startMs))
            segment = toJson(*seg);

        Json j{{"active", true},
               {"accountId", s->accountId},
               {"itemId", s->item.id},
               {"item", lightItem(s->item)},
               {"method", playMethodId(s->info.method)},
               {"loading", !loaded && !failed},
               {"playing", loaded && !paused && !eof && !failed},
               {"paused", paused},
               {"buffering", (loaded && (cachePause || seeking)) || (!loaded && !failed)},
               {"ended", loaded && eof},
               {"positionMs", pos},
               {"durationMs", durationLocked()},
               {"bufferedMs", loaded ? s->info.streamStartMs + static_cast<int64_t>(std::llround(cacheTime * 1000)) : 0},
               {"speed", speed},
               {"audioIndex", s->audio},
               {"subtitleIndex", s->subtitle},
               {"audio", audio},
               {"subtitles", subtitles},
               {"chapters", chapters},
               {"segments", segments},
               {"segment", segment},
               {"next", s->next ? lightItem(*s->next) : Json(nullptr)},
               {"width", width},
               {"height", height},
               {"fit", fit},
               {"subtitleDelayMs", subtitleDelayMs},
               {"autoplayNext", settings.autoplayNext},
               {"skipIntro", settings.skipIntro},
               {"error", s->error},
               {"info", Json{{"aid", aid}, {"sid", sid}, {"hwdec", hwdec}, {"videoCodec", videoCodec}}}};
        return j;
    }

    // The state without what changes all the time, to tell whether it's worth an event.
    static std::string keyOf(Json state) {
        state.erase("positionMs");
        state.erase("bufferedMs");
        return state.dump();
    }

    // ---------------------------------------------------------------- events from mpv (the event thread)

    void eventLoop() {
        while (!quitting) {
            mpv_event* e = mpv_wait_event(mpv, 0.25);
            if (e->event_id == MPV_EVENT_SHUTDOWN) break;
            if (e->event_id != MPV_EVENT_NONE) handle(*e);
            tick();
        }
    }

    void handle(const mpv_event& e) {
        switch (e.event_id) {
        case MPV_EVENT_PROPERTY_CHANGE:
            onProperty(e.reply_userdata, *static_cast<mpv_event_property*>(e.data));
            break;
        case MPV_EVENT_HOOK: {
            const auto* h = static_cast<mpv_event_hook*>(e.data);
            if (std::strcmp(h->name, "on_preloaded") == 0) onPreloaded();
            mpv_hook_continue(mpv, h->id);
            break;
        }
        case MPV_EVENT_FILE_LOADED: onLoaded(); break;
        case MPV_EVENT_END_FILE: onEnd(*static_cast<mpv_event_end_file*>(e.data)); break;
        case MPV_EVENT_PLAYBACK_RESTART: {
            std::lock_guard<std::mutex> g(m);
            if (seekPending && s && s->started && !s->stopped) reportLocked(PlaybackReport::Event::Seek, positionLocked());
            seekPending = false;
            break;
        }
        case MPV_EVENT_LOG_MESSAGE: {
            const auto* msg = static_cast<mpv_event_log_message*>(e.data);
            std::string text = msg->text ? msg->text : "";
            while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
            log::warn(kTag, std::string("mpv ") + (msg->prefix ? msg->prefix : "") + ": " + text);
            break;
        }
        default: break;
        }
    }

    void onProperty(uint64_t id, const mpv_event_property& p) {
        std::lock_guard<std::mutex> g(m);
        const bool none = p.format == MPV_FORMAT_NONE || !p.data;
        auto flag = [&] { return !none && p.format == MPV_FORMAT_FLAG && *static_cast<int*>(p.data) != 0; };
        auto dbl = [&] { return !none && p.format == MPV_FORMAT_DOUBLE ? *static_cast<double*>(p.data) : 0.0; };
        auto i64 = [&] { return !none && p.format == MPV_FORMAT_INT64 ? *static_cast<int64_t*>(p.data) : int64_t{0}; };
        auto str = [&] {
            return !none && p.format == MPV_FORMAT_STRING && *static_cast<char**>(p.data)
                       ? std::string(*static_cast<char**>(p.data))
                       : std::string();
        };
        switch (id) {
        case kPause: paused = flag(); break;
        case kCachePause: cachePause = flag(); break;
        case kSeeking: seeking = flag(); break;
        case kEof: eof = flag(); break;
        case kTime:
            if (!none) timePos = dbl();
            break;
        case kDuration: duration = dbl(); break;
        case kCacheTime: cacheTime = dbl(); break;
        case kWidth: width = i64(); break;
        case kHeight: height = i64(); break;
        case kAid: aid = str(); break;
        case kSid: sid = str(); break;
        case kHwdec: hwdec = str(); break;
        case kVideoCodec: videoCodec = str(); break;
        default: break;
        }
    }

    // The file is open and its tracks known; nothing is decoded yet. Choose the server's tracks.
    void onPreloaded() {
        PlaybackInfo info;
        int audio = -1, subtitle = -1;
        {
            std::lock_guard<std::mutex> g(m);
            if (!s) return;
            info = s->info;
            audio = s->audio;
            subtitle = s->subtitle;
        }
        const Json tracks = node("track-list");
        selectAudio(info, audio, tracks);
        selectSubtitle(info, subtitle, tracks);
    }

    void onLoaded() {
        std::lock_guard<std::mutex> g(m);
        loaded = true;
        eof = false;  // a file that just opened isn't at its end, whatever an older event said
        if (!s) return;
        if (!s->started) {
            s->started = true;
            s->stopped = false;
            reportedPaused = paused;
            lastProgress = Clock::now();
            reportLocked(PlaybackReport::Event::Start, positionLocked());
        }
    }

    void onEnd(const mpv_event_end_file& ef) {
        if (ef.reason != MPV_END_FILE_REASON_ERROR) return;
        Json event;
        {
            std::lock_guard<std::mutex> g(m);
            if (!s) return;
            if (ef.playlist_entry_id && s->entryId && ef.playlist_entry_id != s->entryId) return;  // an older file
            s->error = std::string("This video couldn't be played (") + mpv_error_string(ef.error) + ")";
            stopSessionLocked();
            loaded = false;
            event = Json{{"itemId", s->item.id}, {"message", s->error}};
        }
        log::warn(kTag, event["message"].get<std::string>());
        if (host.emit) host.emit("video.error", event);
    }

    // Four times a second: progress reports, the end, intros, and an event when the state changed.
    void tick() {
        Json emitState;
        std::optional<int64_t> skipTo;
        {
            std::lock_guard<std::mutex> g(m);
            if (s && loaded && s->error.empty()) {
                const int64_t pos = positionLocked();
                const auto now = Clock::now();
                if (eof && s->started && !s->stopped) {
                    // Played to the end: report the whole length, so it counts as watched.
                    reportLocked(PlaybackReport::Event::Stop, std::max(pos, durationLocked()));
                    s->stopped = true;
                } else if (!eof && s->started && s->stopped && !paused) {
                    // Watching again after the end.
                    s->stopped = false;
                    reportedPaused = false;
                    lastProgress = now;
                    reportLocked(PlaybackReport::Event::Start, pos);
                }
                if (s->started && !s->stopped && paused != reportedPaused) {
                    reportedPaused = paused;
                    lastProgress = now;
                    reportLocked(paused ? PlaybackReport::Event::Pause : PlaybackReport::Event::Unpause, pos);
                }
                if (s->started && !s->stopped && !paused && now - lastProgress >= std::chrono::seconds(10)) {
                    lastProgress = now;
                    reportLocked(PlaybackReport::Event::Progress, pos);
                }
                if (const MediaSegment* seg = segmentLocked(pos);
                    seg && skippable(seg->type) && settings.skipIntro == "auto" && !s->autoSkipped.count(seg->startMs)) {
                    s->autoSkipped.insert(seg->startMs);
                    skipTo = seg->endMs;
                }
            }
            Json state = stateLocked();
            std::string key = keyOf(state);
            if (key != lastEmitted) {
                lastEmitted = std::move(key);
                emitState = std::move(state);
            }
        }
        if (skipTo) seekTo(*skipTo);
        if (!emitState.is_null() && host.emit) host.emit("video.state", emitState);
    }

    // ---------------------------------------------------------------- matching the server's tracks to mpv's

    // mpv's track id for one of the server's embedded tracks: the same FFmpeg stream number, else the same
    // place among the tracks of its kind. -1 when there's none.
    static int64_t mpvTrack(const Json& tracks, const char* type, const MediaSource& source, int index) {
        const MediaStream::Kind kind = std::strcmp(type, "audio") == 0 ? MediaStream::Kind::Audio : MediaStream::Kind::Subtitle;
        int ordinal = -1, n = 0;
        for (const auto& st : source.streams) {
            if (st.kind != kind || st.isExternal) continue;
            if (st.index == index) ordinal = n;
            n++;
        }
        std::vector<const Json*> ours;
        if (tracks.is_array())
            for (const auto& t : tracks)
                if (textOr(t, "type", "") == type && !flagOr(t, "external", false)) ours.push_back(&t);
        for (const Json* t : ours)
            if (t->contains("ff-index") && (*t)["ff-index"].is_number() && (*t)["ff-index"].get<int>() == index)
                return (*t)["id"].get<int64_t>();
        if (ordinal >= 0 && ordinal < static_cast<int>(ours.size())) return (*ours[static_cast<size_t>(ordinal)])["id"].get<int64_t>();
        return -1;
    }

    static int64_t firstTrack(const Json& tracks, const char* type) {
        if (tracks.is_array())
            for (const auto& t : tracks)
                if (textOr(t, "type", "") == type && !flagOr(t, "external", false)) return t["id"].get<int64_t>();
        return -1;
    }

    void selectAudio(const PlaybackInfo& info, int audio, const Json& tracks) {
        // A converted stream holds only the audio asked for.
        int64_t id = -1;
        if (info.method != PlayMethod::Transcode && audio >= 0) id = mpvTrack(tracks, "audio", info.source, audio);
        property("aid", id > 0 ? std::to_string(id) : "auto");
    }

    void selectSubtitle(const PlaybackInfo& info, int subtitle, const Json& tracks) {
        if (subtitle < 0) {
            property("sid", "no");
            return;
        }
        const MediaStream* st = streamAt(info.source, MediaStream::Kind::Subtitle, subtitle);
        if (st && !st->deliveryUrl.empty()) {
            // A file of its own, read like the video.
            const std::string uri = streamUri(st->deliveryUrl, info.headers);
            if (tracks.is_array())
                for (const auto& t : tracks)
                    if (textOr(t, "type", "") == "sub" && textOr(t, "external-filename", "") == uri) {
                        property("sid", std::to_string(t["id"].get<int64_t>()));
                        return;
                    }
            const std::string title = st->displayTitle.empty() ? st->language : st->displayTitle;
            command({"sub-add", uri.c_str(), "select", title.c_str(), st->language.c_str()});
            return;
        }
        const int64_t id = info.method == PlayMethod::Transcode ? firstTrack(tracks, "sub")
                                                                : mpvTrack(tracks, "sub", info.source, subtitle);
        property("sid", id > 0 ? std::to_string(id) : "no");
    }

    // ---------------------------------------------------------------- starting

    // Plays what the server said, replacing whatever was playing.
    void start(const std::string& accountId, MediaItem item, PlaybackInfo info, TrackChoice tracks, int64_t startMs,
               const Session* carry) {
        const std::string uri = streamUri(info.url, info.headers);
        bool newItem = false;
        uint64_t myGen = 0;
        bool lookUpNext = false;
        bool transcode = false;
        MediaItem episode;
        {
            std::lock_guard<std::mutex> g(m);
            stopSessionLocked();
            newItem = !s || s->item.id != item.id;
            Session n;
            n.gen = myGen = ++gen;
            n.accountId = accountId;
            n.item = std::move(item);
            n.info = std::move(info);
            n.audio = tracks.audio;
            n.subtitle = tracks.subtitle;
            n.startMs = startMs;
            if (carry) {
                n.next = carry->next;
                n.nextKnown = carry->nextKnown;
                n.autoSkipped = carry->autoSkipped;
            }
            lookUpNext = !n.nextKnown && n.item.type == ItemType::Episode && host.nextEpisode;
            if (lookUpNext) episode = n.item;
            transcode = n.info.method == PlayMethod::Transcode;
            s = std::move(n);
            loaded = false;
            eof = false;
            // Where it'll be once open (a converted stream starts there; its own clock starts at 0).
            timePos = transcode ? 0.0 : static_cast<double>(startMs) / 1000.0;
            cacheTime = 0;
            seekPending = false;
            if (newItem) {
                speed = 1;
                subtitleDelayMs = 0;
            }
        }
        if (lookUpNext) {
            queue([this, myGen, acc = accountId, episode] {
                std::optional<MediaItem> next;
                try {
                    next = host.nextEpisode(acc, episode);
                } catch (const std::exception& e) {
                    log::warn(kTag, std::string("Couldn't find the next episode: ") + e.what());
                }
                std::lock_guard<std::mutex> g(m);
                if (s && s->gen == myGen) {
                    s->next = std::move(next);
                    s->nextKnown = true;
                }
            });
        }
        if (newItem) {
            property("speed", "1");
            property("sub-delay", "0");
        }
        // A converted stream already starts where it was asked to.
        property("start", seconds(transcode ? 0 : startMs));
        property("pause", "no");
        const char* args[] = {"loadfile", uri.c_str(), "replace", nullptr};
        mpv_node result;
        if (const int e = mpv_command_ret(mpv, args, &result); e < 0) {
            std::lock_guard<std::mutex> g(m);
            if (s && s->gen == myGen) s->error = std::string("The video player couldn't open it (") + mpv_error_string(e) + ")";
            return;
        }
        const Json r = fromNode(result);
        mpv_free_node_contents(&result);
        std::lock_guard<std::mutex> g(m);
        if (s && s->gen == myGen && r.is_object() && r.contains("playlist_entry_id") && r["playlist_entry_id"].is_number())
            s->entryId = r["playlist_entry_id"].get<int64_t>();
    }

    void openWith(const VideoOpen& o, const VideoSettings& st) {
        MediaItem item = host.item(o.accountId, o.itemId);
        PlaybackRequest req;
        req.itemId = o.itemId;
        req.mediaSourceId = o.mediaSourceId;
        req.audioIndex = o.audioIndex;
        req.subtitleIndex = o.subtitleIndex;
        req.startMs = std::max<int64_t>(0, o.startMs);
        req.maxBitrate = st.maxBitrate;
        req.video = true;
        PlaybackInfo info = host.playbackInfo(o.accountId, req);
        const TrackChoice c = chooseTracks(info.source, st, o.audioIndex, o.subtitleIndex);
        if (info.method == PlayMethod::Transcode && (c.audio != req.audioIndex || c.subtitle != req.subtitleIndex)) {
            // The server converts with the tracks it's told: ask again with the ones chosen.
            req.mediaSourceId = info.mediaSourceId;
            req.audioIndex = c.audio;
            req.subtitleIndex = c.subtitle < 0 ? -2 : c.subtitle;
            info = host.playbackInfo(o.accountId, req);
        }
        start(o.accountId, std::move(item), std::move(info), c, req.startMs, nullptr);
    }

    // Asks the server again for the same item from startMs (a converted stream: seeking or changing tracks).
    void restart(int64_t startMs, int audio, int subtitle) {
        Session old;
        VideoSettings st;
        {
            std::lock_guard<std::mutex> g(m);
            if (!s) return;
            old = *s;
            st = settings;
        }
        PlaybackRequest req;
        req.itemId = old.item.id;
        req.mediaSourceId = old.info.mediaSourceId;
        req.audioIndex = audio;
        req.subtitleIndex = subtitle < 0 ? -2 : subtitle;
        req.startMs = std::max<int64_t>(0, startMs);
        req.maxBitrate = st.maxBitrate;
        req.video = true;
        PlaybackInfo info = host.playbackInfo(old.accountId, req);
        start(old.accountId, old.item, std::move(info), TrackChoice{audio, subtitle}, req.startMs, &old);
    }

    void seekTo(int64_t positionMs) {
        bool transcode = false;
        int audio = -1, subtitle = -1;
        int64_t target = 0;
        {
            std::lock_guard<std::mutex> g(m);
            if (!s) return;
            const int64_t length = durationLocked();
            target = std::clamp<int64_t>(positionMs, 0, length > 0 ? length : positionMs);
            transcode = s->info.method == PlayMethod::Transcode;
            audio = s->audio;
            subtitle = s->subtitle;
            if (!loaded) {
                // Not open yet: it'll start there.
                if (!transcode) s->startMs = target;
            } else {
                seekPending = true;
            }
        }
        if (transcode) {
            restart(target, audio, subtitle);
            return;
        }
        const std::string at = seconds(target);
        command({"seek", at.c_str(), "absolute"});
    }
};

bool VideoPlayer::available() { return true; }

VideoPlayer::VideoPlayer(VideoHost host, VideoOptions options)
    : impl_(std::make_unique<Impl>(std::move(host), std::move(options))) {}

VideoPlayer::~VideoPlayer() = default;

void VideoPlayer::setSettings(const VideoSettings& settings) {
    {
        std::lock_guard<std::mutex> g(impl_->m);
        impl_->settings = settings;
    }
    impl_->applySettings(settings, false);
}

VideoSettings VideoPlayer::settings() const {
    std::lock_guard<std::mutex> g(impl_->m);
    return impl_->settings;
}

void VideoPlayer::open(const VideoOpen& request) { impl_->openWith(request, settings()); }

void VideoPlayer::pause() { impl_->property("pause", "yes"); }

void VideoPlayer::resume() {
    bool ended = false;
    {
        std::lock_guard<std::mutex> g(impl_->m);
        ended = impl_->loaded && impl_->eof;
    }
    if (ended) impl_->seekTo(0);  // at the end, Play starts again
    impl_->property("pause", "no");
}

void VideoPlayer::toggle() {
    bool playing = false;
    {
        std::lock_guard<std::mutex> g(impl_->m);
        playing = !impl_->paused && !impl_->eof;
    }
    if (playing)
        pause();
    else
        resume();
}

void VideoPlayer::seek(int64_t positionMs) { impl_->seekTo(positionMs); }

void VideoPlayer::setAudio(int index) {
    Impl& i = *impl_;
    PlaybackInfo info;
    bool transcode = false;
    int subtitle = -1;
    int64_t pos = 0;
    {
        std::lock_guard<std::mutex> g(i.m);
        if (!i.s) throw Error(ErrorCode::InvalidArgument, "Nothing is playing");
        if (!streamAt(i.s->info.source, MediaStream::Kind::Audio, index))
            throw Error(ErrorCode::NotFound, "There's no such audio track");
        if (i.s->audio == index) return;
        transcode = i.s->info.method == PlayMethod::Transcode;
        subtitle = i.s->subtitle;
        pos = i.positionLocked();
        if (!transcode) i.s->audio = index;
        info = i.s->info;
    }
    if (transcode) {
        i.restart(pos, index, subtitle);
        return;
    }
    i.selectAudio(info, index, i.node("track-list"));
}

void VideoPlayer::setSubtitle(int index) {
    Impl& i = *impl_;
    PlaybackInfo info;
    bool transcode = false;
    int audio = -1;
    int64_t pos = 0;
    {
        std::lock_guard<std::mutex> g(i.m);
        if (!i.s) throw Error(ErrorCode::InvalidArgument, "Nothing is playing");
        const MediaStream* st = index < 0 ? nullptr : streamAt(i.s->info.source, MediaStream::Kind::Subtitle, index);
        if (index >= 0 && !st) throw Error(ErrorCode::NotFound, "There's no such subtitle track");
        if (i.s->subtitle == index) return;
        // A converted stream carries the subtitles it was asked for; ones sent separately are added here.
        transcode = i.s->info.method == PlayMethod::Transcode && st && st->deliveryUrl.empty();
        audio = i.s->audio;
        pos = i.positionLocked();
        if (!transcode) i.s->subtitle = index;
        info = i.s->info;
    }
    if (transcode) {
        i.restart(pos, audio, index);
        return;
    }
    i.selectSubtitle(info, index, i.node("track-list"));
}

void VideoPlayer::setSpeed(double speed) {
    speed = std::clamp(speed, 0.25, 4.0);
    {
        std::lock_guard<std::mutex> g(impl_->m);
        impl_->speed = speed;
    }
    char b[32];
    std::snprintf(b, sizeof b, "%.3f", speed);
    impl_->property("speed", b);
}

void VideoPlayer::setSubtitleDelay(int64_t ms) {
    ms = std::clamp<int64_t>(ms, -600000, 600000);
    {
        std::lock_guard<std::mutex> g(impl_->m);
        impl_->subtitleDelayMs = ms;
    }
    impl_->property("sub-delay", seconds(ms));
}

void VideoPlayer::setFit(const std::string& fit) {
    if (fit != "fit" && fit != "fill" && fit != "stretch") throw Error(ErrorCode::InvalidArgument, "Fit is fit, fill or stretch");
    {
        std::lock_guard<std::mutex> g(impl_->m);
        impl_->fit = fit;
    }
    impl_->property("keepaspect", fit == "stretch" ? "no" : "yes");
    impl_->property("panscan", fit == "fill" ? "1.0" : "0.0");
}

bool VideoPlayer::skipSegment() {
    int64_t to = 0;
    {
        std::lock_guard<std::mutex> g(impl_->m);
        const MediaSegment* seg = impl_->segmentLocked(impl_->positionLocked());
        if (!seg) return false;
        impl_->s->autoSkipped.insert(seg->startMs);
        to = seg->endMs;
    }
    impl_->seekTo(to);
    return true;
}

bool VideoPlayer::playNext() {
    VideoOpen o;
    VideoSettings st;
    {
        std::lock_guard<std::mutex> g(impl_->m);
        if (!impl_->s || !impl_->s->next) return false;
        o.accountId = impl_->s->accountId;
        o.itemId = impl_->s->next->id;
        st = impl_->settings;
        // The next episode keeps the languages chosen for this one.
        const MediaSource& src = impl_->s->info.source;
        if (const MediaStream* a = streamAt(src, MediaStream::Kind::Audio, impl_->s->audio); a && !a->language.empty())
            st.audioLanguage = a->language;
        if (const MediaStream* sub = streamAt(src, MediaStream::Kind::Subtitle, impl_->s->subtitle)) {
            st.subtitleMode = sub->isForced ? "forced" : "always";
            st.subtitleLanguage = sub->language;
        } else {
            st.subtitleMode = "off";
        }
    }
    impl_->openWith(o, st);
    return true;
}

void VideoPlayer::stop() {
    {
        std::lock_guard<std::mutex> g(impl_->m);
        impl_->stopSessionLocked();
        impl_->s.reset();
        impl_->loaded = false;
        impl_->eof = false;
    }
    impl_->command({"stop"});
    std::lock_guard<std::mutex> g(impl_->streamsMutex);
    impl_->streams.clear();
}

void VideoPlayer::setWindow(int64_t window, int width, int height) {
    Impl& i = *impl_;
    int64_t old = 0;
    {
        std::lock_guard<std::mutex> g(i.m);
        old = i.window;
        i.window = window;
        i.windowWidth = width;
        i.windowHeight = height;
    }
    if (i.opts.videoOutput == "null") return;
    if (old != 0 && old != window) {
        // Stop drawing before the old window goes away.
        i.property("vo", "null");
        int64_t none = 0;
        mpv_set_property(i.mpv, "wid", MPV_FORMAT_INT64, &none);
    }
#ifdef __ANDROID__
    if (window != 0 && width > 0 && height > 0)
        i.property("android-surface-size", std::to_string(width) + "x" + std::to_string(height));
#endif
    if (window != 0 && old != window) {
        int64_t wid = window;
        mpv_set_property(i.mpv, "wid", MPV_FORMAT_INT64, &wid);
        i.property("vo", "gpu");
    }
}

Json VideoPlayer::state() const {
    std::lock_guard<std::mutex> g(impl_->m);
    return impl_->stateLocked();
}

#else  // builds without libmpv

struct VideoPlayer::Impl {};

bool VideoPlayer::available() { return false; }
VideoPlayer::VideoPlayer(VideoHost, VideoOptions) { throw Error(ErrorCode::Unsupported, "This build has no video player"); }
VideoPlayer::~VideoPlayer() = default;
void VideoPlayer::setSettings(const VideoSettings&) {}
VideoSettings VideoPlayer::settings() const { return {}; }
void VideoPlayer::open(const VideoOpen&) {}
void VideoPlayer::pause() {}
void VideoPlayer::resume() {}
void VideoPlayer::toggle() {}
void VideoPlayer::seek(int64_t) {}
void VideoPlayer::setAudio(int) {}
void VideoPlayer::setSubtitle(int) {}
void VideoPlayer::setSpeed(double) {}
void VideoPlayer::setSubtitleDelay(int64_t) {}
void VideoPlayer::setFit(const std::string&) {}
bool VideoPlayer::skipSegment() { return false; }
bool VideoPlayer::playNext() { return false; }
void VideoPlayer::stop() {}
void VideoPlayer::setWindow(int64_t, int, int) {}
Json VideoPlayer::state() const { return Json::object(); }

#endif

} // namespace finstack
