// The DJ Deck's controls: the keyboard (Mixxx's layout), controller mappings (the Pioneer one built in, learned ones
// saved and read back), what controls are called, and the ready-made sets.
#include <doctest.h>

#include <map>
#include <set>

#include "../../core/src/deck.hpp"

using namespace firefin;
using namespace firefin::deck_controls;

TEST_CASE("the DJ Deck's keys are Mixxx's layout, one control to a key") {
    CHECK(keyControl("d", false) == "A.play");
    CHECK(keyControl("l", false) == "B.play");
    CHECK(keyControl("f", false) == "A.cue");
    CHECK(keyControl(";", false) == "B.cue");
    CHECK(keyControl("z", false) == "A.hot1");
    CHECK(keyControl("m", false) == "B.hot1");
    CHECK(keyControl("1", false) == "A.sync");
    CHECK(keyControl("6", false) == "B.sync");
    CHECK(keyControl("w", true) == "A.loopDouble");
    CHECK(keyControl("w", false) == "A.loopHalf");
    CHECK(keyControl("b", false).empty());
    const Json hints = keyHints();
    CHECK(hints["A.play"] == "D");
    CHECK(hints["mix.center"] == "Space");
    CHECK_FALSE(hints.contains("A.hot5"));
    // Every control on one key only (so the hints on the buttons are right).
    std::map<std::string, int> uses;
    for (const char* k : {"a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "k", "l", "m", "n", "o", "p", "q", "r", "s", "t",
                          "u", "v", "w", "x", "y", "z", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", ";", ",", ".", "/",
                          "f1", "f2", "f3", "f4", "f5", "f6", "f7", "space", "enter"})
        if (const std::string id = keyControl(k, false); !id.empty()) uses[id]++;
    for (const auto& [id, n] : uses) CHECK_MESSAGE(n == 1, id << " is on " << n << " keys");
    CHECK(keyHelp().size() == 18);
}

TEST_CASE("controller mappings: Pioneer's built in, learned ones survive saving") {
    const MidiMap& m = MidiMap::pioneer400();
    CHECK(m.bindings.at(MidiKey{false, 0, 0x0B}) == "A.play");
    CHECK(m.bindings.at(MidiKey{false, 1, 0x0B}) == "B.play");
    CHECK(m.bindings.at(MidiKey{true, 6, 0x1F}) == "mix.xfader");
    CHECK(m.bindings.at(MidiKey{false, 7, 0x00}) == "A.hot1");
    CHECK(m.bindings.at(MidiKey{false, 9, 0x64}) == "B.loop4");
    CHECK(MidiMap::forDevice("DDJ-FLX4 MIDI 1") == &MidiMap::pioneer400());
    CHECK(MidiMap::forDevice("Some Keyboard") == nullptr);
    const MidiMap back = MidiMap::fromJson(Json::parse(m.toJson().dump()));
    CHECK(back.bindings == m.bindings);
    CHECK(back.inverted == m.inverted);
    CHECK(back.name == m.name);
    CHECK(MidiKey{true, 0, 0x13}.text() == "CC 13 ch 1");
    CHECK(MidiKey::parse("n:7:3")->num == 3);
    CHECK_FALSE(MidiKey::parse("rubbish"));
}

TEST_CASE("controls are named as the screen shows them") {
    CHECK(label("A.play") == "Deck A: Play / pause");
    CHECK(label("B.hot3") == "Deck B: Hot cue 3");
    CHECK(label("B.hot3.clear") == "Deck B: Hot cue 3 (clear)");
    CHECK(label("mix.xfader") == "Crossfader");
    CHECK(label("browse.load") == "Load selected song");
    CHECK(deckOf("A.eqLo") == 0);
    CHECK(deckOf("B.fader") == 1);
    CHECK(deckOf("mix.master") == -1);
}

TEST_CASE("the DJ Deck's sets: one style's songs, two per artist at most, building to a peak") {
    std::vector<mixes::Song> songs;
    for (int i = 0; i < 40; i++) {
        mixes::Song s;
        s.id = "s" + std::to_string(i);
        s.name = "Song " + std::to_string(i);
        s.artist = "Artist " + std::to_string(i % 10);
        s.genres = {i < 30 ? "deep house" : "hip hop"};
        s.durationMs = 240000;
        s.bpm = i < 30 ? 122 + (i % 4) : 92;
        s.energy = (i % 10) / 10.0;
        songs.push_back(s);
    }
    // Half time counts: 61 BPM house is 122.
    songs[0].bpm = 61;
    // Too short, and unmeasured: left out.
    songs[1].durationMs = 60000;
    songs[2].bpm = -1;
    const auto* house = deck_sets::style("house");
    REQUIRE(house);
    const auto c = deck_sets::candidates(*house, songs);
    CHECK(c.size() == 28);
    CHECK(c[0].bpm == 122);
    const auto set = deck_sets::build(*house, songs, 7);
    CHECK(set.size() == 18);
    std::map<std::string, int> perArtist;
    std::set<std::string> ids;
    for (const auto& p : set) {
        perArtist[songs[std::stoi(p.id.substr(1))].artist]++;
        ids.insert(p.id);
    }
    for (const auto& [a, n] : perArtist) CHECK(n <= 2);
    CHECK(ids.size() == set.size());
    // The peak's songs (before the closer) are the most energetic.
    CHECK(set[set.size() - 2].energy >= set[0].energy);
    CHECK_FALSE(deck_sets::build(*house, songs, 8).empty());
    CHECK(deck_sets::candidates(*deck_sets::style("hiphop"), songs).size() == 10);
    CHECK(deck_sets::candidates(*deck_sets::style("techno"), songs).empty());
}
