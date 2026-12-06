#include "dj_clips.hpp"

#include <atomic>
#include <clocale>
#include <mutex>
#include <thread>

#include "finstack/error.hpp"

#ifdef FINSTACK_HAS_MPV
#include <mpv/client.h>
#endif

namespace finstack {

#ifdef FINSTACK_HAS_MPV
struct DjClips::Impl {
    std::function<void(bool)> duck;
    mpv_handle* mpv = nullptr;
    std::thread events;
    std::atomic<bool> quitting{false};
    std::mutex m;
    bool duckNext = false;  // the file being loaded turns the music down
    bool ducked = false;

    void option(const char* k, const char* v) { mpv_set_option_string(mpv, k, v); }

    void loop() {
        while (!quitting) {
            mpv_event* e = mpv_wait_event(mpv, -1);
            if (e->event_id == MPV_EVENT_SHUTDOWN) break;
            if (e->event_id == MPV_EVENT_START_FILE || e->event_id == MPV_EVENT_END_FILE) {
                bool want = false;
                {
                    std::lock_guard<std::mutex> g(m);
                    want = e->event_id == MPV_EVENT_START_FILE && duckNext;
                    if (want == ducked) continue;
                    ducked = want;
                }
                if (duck) duck(want);
            }
        }
    }
};

DjClips::DjClips(std::function<void(bool)> duck) : impl_(std::make_unique<Impl>()) {
    impl_->duck = std::move(duck);
    std::setlocale(LC_NUMERIC, "C");  // mpv won't start otherwise
    impl_->mpv = mpv_create();
    if (!impl_->mpv) throw Error(ErrorCode::Internal, "The DJ's voice player couldn't start");
    impl_->option("config", "no");
    impl_->option("terminal", "no");
    impl_->option("idle", "yes");
    impl_->option("video", "no");
    impl_->option("audio-display", "no");
    impl_->option("input-default-bindings", "no");
    impl_->option("load-scripts", "no");
    impl_->option("ytdl", "no");
    if (mpv_initialize(impl_->mpv) < 0) {
        mpv_terminate_destroy(impl_->mpv);
        impl_->mpv = nullptr;
        throw Error(ErrorCode::Internal, "The DJ's voice player couldn't start");
    }
    impl_->events = std::thread([i = impl_.get()] { i->loop(); });
}

DjClips::~DjClips() {
    impl_->quitting = true;
    mpv_wakeup(impl_->mpv);
    if (impl_->events.joinable()) impl_->events.join();
    mpv_terminate_destroy(impl_->mpv);
    if (impl_->ducked && impl_->duck) impl_->duck(false);
}

bool DjClips::available() { return true; }

void DjClips::play(const std::string& path, bool duck) {
    {
        std::lock_guard<std::mutex> g(impl_->m);
        impl_->duckNext = duck;
    }
    const char* cmd[] = {"loadfile", path.c_str(), "replace", nullptr};
    mpv_command(impl_->mpv, cmd);
}

void DjClips::stop() {
    const char* cmd[] = {"stop", nullptr};
    mpv_command(impl_->mpv, cmd);
}
#else
struct DjClips::Impl {};
DjClips::DjClips(std::function<void(bool)>) { throw Error(ErrorCode::Unsupported, "This build can't play the DJ's voice"); }
DjClips::~DjClips() = default;
bool DjClips::available() { return false; }
void DjClips::play(const std::string&, bool) {}
void DjClips::stop() {}
#endif

} // namespace finstack
