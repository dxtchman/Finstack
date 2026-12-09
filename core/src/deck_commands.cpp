// The DJ Deck's commands (dj.deck.*): see docs/core-commands.md.
#include <array>

#include "firefin/core.hpp"
#include "firefin/error.hpp"
#include "deck.hpp"
#include "params.hpp"
#include "sonica/decoder.hpp"

namespace firefin {

using namespace params;

DjDeck& Core::deck() {
    std::lock_guard<std::mutex> lock(deckMutex_);
    if (!deck_) {
        if (!MusicPlayer::available()) throw Error(ErrorCode::Unsupported, "This build has no music player");
        musicPlayer();  // made first: the deck plays through it
        DjDeck::Host host;
        host.open = [this](const Json& song, std::string* error) { return musicPlayer().openSong(song, error); };
        host.takeOutput = [this](std::function<void(float*, int, int)> render) { musicPlayer().setExternal(std::move(render)); };
        host.pauseMusic = [this] {
            if (MusicPlayer* m = musicPlayerIfAny()) m->pause();
            pauseVideo();
        };
        host.outputName = [this] {
            const Json s = musicPlayer().state();
            return s.value("output", std::string());
        };
        host.beat = [this](const std::string& accountId, const std::string& id) -> std::optional<std::pair<double, double>> {
            const Json a = musicLibrary_->analysis(accountId, id);
            if (!a.is_array() || a.size() < 4 || !a[2].is_number() || !a[3].is_number() || a[2].get<double>() <= 0)
                return std::nullopt;
            return std::make_pair(a[2].get<double>(), a[3].get<double>());
        };
        host.getSetting = [this](const std::string& key, const Json& fallback) { return getSetting(key, fallback); };
        host.setSetting = [this](const std::string& key, const Json& value) { setSetting(key, value); };
        host.emit = [this](const std::string& type, const Json& data) { emit(type, data); };
        host.songs = [this](const std::string& accountId, const Json& p) { return musicLibrary_->songs(accountId, p); };
        host.allSongs = [this](const std::string& accountId, std::vector<mixes::Song>& out) {
            mixes::Inputs in;
            musicLibrary_->mixInputs(accountId, in);
            out = std::move(in.songs);
        };
        host.songsById = [this](const std::string& accountId, const std::vector<std::string>& ids) {
            return musicLibrary_->songsById(accountId, ids);
        };
        host.computer = config_.platform != "android" && config_.platform != "ios";
        deck_ = std::make_unique<DjDeck>(std::move(host));
    }
    return *deck_;
}

void Core::releaseDeck() {
    DjDeck* d = nullptr;
    {
        std::lock_guard<std::mutex> lock(deckMutex_);
        d = deck_.get();
    }
    if (d) d->release();
}

namespace {

int deckParam(const Json& p) {
    const Json& d = required(p, "deck");
    if (d.is_string()) {
        if (d.get<std::string>() == "A") return 0;
        if (d.get<std::string>() == "B") return 1;
    } else if (d.is_number_integer() && (d.get<int>() == 0 || d.get<int>() == 1)) {
        return d.get<int>();
    }
    throw Error(ErrorCode::InvalidArgument, "deck must be \"A\" or \"B\"");
}

} // namespace

void Core::registerDeckCommands() {
    commands_["dj.deck.open"] = [this](const Json& p) { return deck().open(optString(p, "accountId")); };
    commands_["dj.deck.close"] = [this](const Json&) {
        deck().close();
        return Json::object();
    };
    commands_["dj.deck.state"] = [this](const Json&) { return deck().state(); };
    commands_["dj.deck.send"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        std::vector<Json> songs = songsFor(accountId, p);
        if (songs.empty()) throw Error(ErrorCode::NotFound, "Those songs aren't in the library");
        return deck().send(accountId, songs);
    };
    commands_["dj.deck.load"] = [this](const Json& p) {
        const int i = deckParam(p);
        Json song;
        if (p.contains("song") && p["song"].is_object()) {
            song = p["song"];
        } else {
            const std::string accountId = requireString(p, "accountId");
            const auto songs = songsFor(accountId, Json{{"ids", Json::array({requireString(p, "id")})}});
            if (songs.empty()) throw Error(ErrorCode::NotFound, "That song isn't in the library");
            song = songs.front();
        }
        return deck().load(i, song);
    };
    commands_["dj.deck.press"] = [this](const Json& p) {
        deck().press(requireString(p, "control"), optBool(p, "down", true));
        if (!p.contains("down")) deck().press(requireString(p, "control"), false);
        return deck().state();
    };
    commands_["dj.deck.set"] = [this](const Json& p) {
        deck().set(requireString(p, "control"), optDouble(p, "value", 0));
        return Json::object();
    };
    commands_["dj.deck.jog"] = [this](const Json& p) {
        deck().jog(deckParam(p), optDouble(p, "turns", 0));
        return Json::object();
    };
    commands_["dj.deck.key"] = [this](const Json& p) {
        return deck().key(requireString(p, "key"), optBool(p, "down", true), optBool(p, "shift", false));
    };
    commands_["dj.deck.keys"] = [](const Json&) {
        return Json{{"hints", deck_controls::keyHints()}, {"help", deck_controls::keyHelp()}};
    };
    commands_["dj.deck.label"] = [](const Json& p) { return Json{{"label", deck_controls::label(requireString(p, "control"))}}; };
    commands_["dj.deck.browse"] = [this](const Json& p) { return deck().browse(p); };
    commands_["dj.deck.sets.apply"] = [this](const Json&) { return deck().useSetSettings(); };
    commands_["dj.deck.sets.queue"] = [this](const Json&) { return deck().queueSet(); };
    commands_["dj.deck.wave"] = [this](const Json& p) {
        return deck().wave(deckParam(p), static_cast<int>(optInt(p, "from", 0)));
    };
    commands_["dj.deck.midi"] = [this](const Json& p) {
        std::vector<std::array<int, 3>> messages;
        const Json& list = required(p, "messages");
        if (list.is_array())
            for (const auto& m : list)
                if (m.is_array() && m.size() >= 3 && m[0].is_number_integer() && m[1].is_number_integer() && m[2].is_number_integer())
                    messages.push_back({m[0].get<int>(), m[1].get<int>(), m[2].get<int>()});
        deck().midi(messages);
        return Json::object();
    };
    commands_["dj.deck.midi.devices"] = [this](const Json& p) {
        deck().midiDevices(optStrings(p, "names"));
        return deck().state()["midi"];
    };
    commands_["dj.deck.midi.learn"] = [this](const Json& p) {
        return deck().learn(optBool(p, "on", true), optString(p, "target"), p.contains("target"))["midi"];
    };
    commands_["dj.deck.midi.preset"] = [this](const Json& p) {
        deck().usePreset(requireString(p, "name"));
        return deck().state()["midi"];
    };
    commands_["dj.deck.outputs"] = [this](const Json&) { return deck().outputs(); };
    commands_["dj.deck.headphones"] = [this](const Json& p) {
        deck().setCueDevice(optString(p, "id"));
        return deck().outputs();
    };
}

} // namespace firefin
