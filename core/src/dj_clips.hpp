// The DJ's lines and the picker's samples on a desktop app with no player of its own for them (the Linux app): a
// small audio-only libmpv beside the music, which is turned down while it talks. Phones and the Mac play the WAV
// files themselves (music.dj.say's "wav").
#pragma once

#include <functional>
#include <memory>
#include <string>

namespace finstack {

class DjClips {
public:
    // duck(true) as a line starts (when asked to), duck(false) as it ends or stops.
    explicit DjClips(std::function<void(bool)> duck);
    ~DjClips();
    DjClips(const DjClips&) = delete;
    DjClips& operator=(const DjClips&) = delete;

    // False when this build has no libmpv.
    static bool available();
    // Plays the file now, replacing whatever is playing.
    void play(const std::string& path, bool duck);
    void stop();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace finstack
