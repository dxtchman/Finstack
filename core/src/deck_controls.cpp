// The DJ Deck's controls by name, the computer keyboard (Mixxx's layout) and DJ controllers' mappings (Pioneer
// DDJ-400 / DDJ-FLX4 built in, others learned). Translated from Sonicwave's DjControls.kt.
#include <cstdio>
#include <vector>

#include "deck.hpp"

namespace firefin::deck_controls {

namespace {

const std::map<std::string, std::string>& names() {
    static const std::map<std::string, std::string> n = {
        {"play", "Play / pause"}, {"cue", "Cue"}, {"sync", "Sync"}, {"keylock", "Key lock"}, {"pfl", "Headphone cue"},
        {"load", "Load"}, {"loop", "Loop"}, {"loopHalf", "Loop ½"}, {"loopDouble", "Loop ×2"}, {"loopIn", "Loop in"},
        {"loopOut", "Loop out"}, {"reloop", "Reloop / exit"}, {"jumpBack", "Beat jump back"},
        {"jumpFwd", "Beat jump forward"}, {"nudgeDown", "Nudge slower"}, {"nudgeUp", "Nudge faster"},
        {"tempoDown", "Tempo down"}, {"tempoUp", "Tempo up"}, {"tempo", "Tempo fader"}, {"tempoReset", "Tempo reset"},
        {"range", "Tempo range"}, {"jogTouch", "Jog wheel touch"}, {"jog", "Jog wheel (scratch)"},
        {"jogRing", "Jog wheel (outer ring)"}, {"jogSearch", "Jog wheel (fast search)"}, {"fader", "Channel fader"},
        {"trim", "Trim"}, {"eqHi", "EQ high"}, {"eqMid", "EQ mid"}, {"eqLo", "EQ low"}, {"filter", "Filter"},
        {"killLo", "Kill low"}, {"killMid", "Kill mid"}, {"killHi", "Kill high"}, {"mix.xfader", "Crossfader"},
        {"mix.master", "Master volume"}, {"mix.cueMix", "Headphones cue/master"}, {"mix.phones", "Headphones volume"},
        {"mix.center", "Crossfader to the middle"}, {"mix.curve", "Crossfader curve"}, {"mix.quantize", "Quantize"},
        {"browse", "Browse"}, {"browse.load", "Load selected song"}, {"shift", "Shift"},
    };
    return n;
}

// Key → control, deck A on the left hand and deck B on the right, the same positions mirrored.
const std::vector<std::pair<std::string, std::string>>& keyMap() {
    static const std::vector<std::pair<std::string, std::string>> m = {
        // Deck A
        {"d", "A.play"}, {"f", "A.cue"}, {"1", "A.sync"}, {"2", "A.loopIn"}, {"3", "A.loopOut"}, {"4", "A.reloop"},
        {"q", "A.loop"}, {"w", "A.loopHalf"}, {"e", "A.nudgeDown"}, {"r", "A.nudgeUp"}, {"t", "A.pfl"},
        {"a", "A.jumpBack"}, {"s", "A.jumpFwd"}, {"g", "A.keylock"}, {"z", "A.hot1"}, {"x", "A.hot2"}, {"c", "A.hot3"},
        {"v", "A.hot4"}, {"f1", "A.tempoDown"}, {"f2", "A.tempoUp"}, {"f3", "A.tempoReset"},
        // Deck B
        {"l", "B.play"}, {";", "B.cue"}, {"6", "B.sync"}, {"7", "B.loopIn"}, {"8", "B.loopOut"}, {"9", "B.reloop"},
        {"u", "B.loop"}, {"i", "B.loopHalf"}, {"o", "B.nudgeDown"}, {"p", "B.nudgeUp"}, {"y", "B.pfl"},
        {"j", "B.jumpBack"}, {"k", "B.jumpFwd"}, {"h", "B.keylock"}, {"m", "B.hot1"}, {",", "B.hot2"}, {".", "B.hot3"},
        {"/", "B.hot4"}, {"f5", "B.tempoDown"}, {"f6", "B.tempoUp"}, {"f7", "B.tempoReset"},
        // Mixer and songs
        {"space", "mix.center"}, {"enter", "browse.load"},
    };
    return m;
}

std::string upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

} // namespace

int deckOf(const std::string& id) {
    if (id.rfind("A.", 0) == 0) return 0;
    if (id.rfind("B.", 0) == 0) return 1;
    return -1;
}

std::string label(const std::string& id) {
    const int deck = deckOf(id);
    const std::string what = deck >= 0 ? id.substr(2) : id;
    std::string name;
    if (what.rfind("hot", 0) == 0 && what.size() > 3) {
        const std::string n = what.substr(3, what.find('.') == std::string::npos ? std::string::npos : what.find('.') - 3);
        name = "Hot cue " + n + (what.size() > 6 && what.substr(what.size() - 6) == ".clear" ? " (clear)" : "");
    } else if (auto it = names().find(what); it != names().end()) {
        name = it->second;
    } else if (auto it2 = names().find(id); it2 != names().end()) {
        name = it2->second;
    } else {
        name = what;
    }
    return deck >= 0 ? std::string("Deck ") + (deck == 0 ? "A" : "B") + ": " + name : name;
}

std::string keyControl(const std::string& key, bool shift) {
    if (shift && key == "w") return "A.loopDouble";
    if (shift && key == "i") return "B.loopDouble";
    for (const auto& [k, id] : keyMap())
        if (k == key) return id;
    return {};
}

Json keyHints() {
    Json h = Json::object();
    for (const auto& [k, id] : keyMap()) h[id] = k == "space" ? "Space" : k == "enter" ? "Enter" : upper(k);
    h["A.loopDouble"] = "⇧W";
    h["B.loopDouble"] = "⇧I";
    h["mix.xfader"] = "← →";
    h["A.load"] = "⇧←";
    h["B.load"] = "⇧→";
    h["browse"] = "↑↓";
    return h;
}

Json keyHelp() {
    return Json::array({
        Json::array({"D / L", "Play / pause"}),
        Json::array({"F / ;", "Cue (stopped: sets it and plays while held; playing: back to it)"}),
        Json::array({"1 / 6", "Sync to the other deck"}),
        Json::array({"Z X C V / M , . /", "Hot cues 1–4 (empty: sets one; Shift: clears it)"}),
        Json::array({"2 3 4 / 7 8 9", "Loop in, loop out, reloop / exit"}),
        Json::array({"Q / U", "Loop 4 beats (again to leave it)"}),
        Json::array({"W / I", "Loop half (Shift: double)"}),
        Json::array({"E R / O P", "Nudge slower / faster while held"}),
        Json::array({"A S / J K", "Beat jump back / forward 4 beats (Shift: 16)"}),
        Json::array({"F1 F2 / F5 F6", "Tempo down / up 0.1% (Shift: 1%)"}),
        Json::array({"F3 / F7", "Tempo back to 0%"}),
        Json::array({"G / H", "Key lock"}),
        Json::array({"T / Y", "Headphone cue"}),
        Json::array({"← →  ·  Space", "Crossfader (hold)  ·  to the middle"}),
        Json::array({"↑ ↓", "Choose a song in the list"}),
        Json::array({"Shift ← / Shift →", "Load the chosen song on deck A / B"}),
        Json::array({"Enter", "Load the chosen song on a deck that's free"}),
        Json::array({"?", "This card"}),
    });
}

// ------------------------------------------------------------------------------------------------------ MIDI

std::string MidiKey::code() const { return std::string(cc ? "c" : "n") + ":" + std::to_string(ch) + ":" + std::to_string(num); }

std::string MidiKey::text() const {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%s%02X ch %d", cc ? "CC " : "Note ", num, ch + 1);
    return buf;
}

std::optional<MidiKey> MidiKey::parse(const std::string& code) {
    const size_t a = code.find(':');
    const size_t b = a == std::string::npos ? std::string::npos : code.find(':', a + 1);
    if (b == std::string::npos) return std::nullopt;
    try {
        MidiKey k;
        k.cc = code.substr(0, a) == "c";
        k.ch = std::stoi(code.substr(a + 1, b - a - 1));
        k.num = std::stoi(code.substr(b + 1));
        return k;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

Json MidiMap::toJson() const {
    Json b = Json::object();
    for (const auto& [k, v] : bindings) b[k.code()] = v;
    return Json{{"name", name}, {"jog", jogPerRev}, {"inv", Json(std::vector<std::string>(inverted.begin(), inverted.end()))}, {"b", b}};
}

MidiMap MidiMap::fromJson(const Json& j) {
    MidiMap m;
    if (!j.is_object()) return m;
    m.name = j.value("name", std::string("Custom"));
    m.jogPerRev = j.value("jog", 720);
    if (auto inv = j.find("inv"); inv != j.end() && inv->is_array())
        for (const auto& s : *inv)
            if (s.is_string()) m.inverted.insert(s.get<std::string>());
    if (auto b = j.find("b"); b != j.end() && b->is_object())
        for (auto it = b->begin(); it != b->end(); ++it)
            if (auto k = MidiKey::parse(it.key()); k && it.value().is_string()) m.bindings[*k] = it.value().get<std::string>();
    return m;
}

// Decks on channels 1 and 2, their pads on 8 and 10, the mixer section (crossfader, filters, browse, load) on 7.
// Anything that doesn't match a given unit can be fixed with Learn.
const MidiMap& MidiMap::pioneer400() {
    static const MidiMap map = [] {
        MidiMap m;
        m.name = "Pioneer DDJ-400 / DDJ-FLX4";
        struct Side {
            const char* deck;
            int ch, pads;
        };
        for (const Side& s : {Side{"A", 0, 7}, Side{"B", 1, 9}}) {
            const std::string d = s.deck;
            const auto n = [&](int num, const std::string& id) { m.bindings[MidiKey{false, s.ch, num}] = d + "." + id; };
            const auto c = [&](int num, const std::string& id) { m.bindings[MidiKey{true, s.ch, num}] = d + "." + id; };
            n(0x0B, "play"); n(0x0C, "cue"); n(0x58, "sync"); n(0x54, "pfl"); n(0x36, "jogTouch");
            n(0x10, "loopIn"); n(0x11, "loopOut"); n(0x4D, "loop"); n(0x51, "loopHalf"); n(0x53, "loopDouble");
            n(0x4C, "loopHalf"); n(0x4E, "loopDouble"); n(0x5C, "keylock"); n(0x60, "tempoReset");
            c(0x00, "tempo"); c(0x13, "fader"); c(0x04, "trim"); c(0x07, "eqHi"); c(0x0B, "eqMid"); c(0x0F, "eqLo");
            c(0x22, "jog"); c(0x21, "jogRing"); c(0x23, "jogRing"); c(0x29, "jogSearch");
            // Performance pads: hot cues (Shift: clear), beat loops, beat jumps.
            static const char* loops[] = {"0.25", "0.5", "1", "2", "4", "8", "16", "32"};
            static const char* jumps[] = {"-1", "1", "-2", "2", "-4", "4", "-8", "8"};
            for (int k = 0; k < 8; k++) {
                m.bindings[MidiKey{false, s.pads, k}] = d + ".hot" + std::to_string(k + 1);
                m.bindings[MidiKey{false, s.pads, 0x08 + k}] = d + ".hot" + std::to_string(k + 1) + ".clear";
                m.bindings[MidiKey{false, s.pads, 0x60 + k}] = d + ".loop" + loops[k];
                m.bindings[MidiKey{false, s.pads, 0x20 + k}] = d + ".jump" + jumps[k];
            }
        }
        m.bindings[MidiKey{true, 6, 0x1F}] = "mix.xfader";
        m.bindings[MidiKey{true, 6, 0x17}] = "A.filter";
        m.bindings[MidiKey{true, 6, 0x18}] = "B.filter";
        m.bindings[MidiKey{true, 6, 0x40}] = "browse";
        m.bindings[MidiKey{false, 6, 0x46}] = "A.load";
        m.bindings[MidiKey{false, 6, 0x47}] = "B.load";
        m.bindings[MidiKey{false, 6, 0x41}] = "browse.load";
        m.bindings[MidiKey{false, 6, 0x3F}] = "shift";
        m.inverted = {"A.tempo", "B.tempo"};
        m.jogPerRev = 720;
        return m;
    }();
    return map;
}

const MidiMap* MidiMap::forDevice(const std::string& name) {
    const std::string n = upper(name);
    for (const char* k : {"DDJ-400", "DDJ400", "FLX4", "FLX-4"})
        if (n.find(k) != std::string::npos) return &pioneer400();
    return nullptr;
}

} // namespace firefin::deck_controls
