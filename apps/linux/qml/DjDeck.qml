import QtQuick
import QtQuick.Controls

// The DJ Deck, as Sonicwave's on the computer: two scrolling waveforms across the top, deck A, the mixer and deck B
// (platters to scratch, tempo, cue, hot cues, loops; trim, EQ, filter, faders, crossfader), and the songs at the
// bottom. Everything shown is the core's dj.deck.state, asked for every frame; every press, knob and key goes to the
// core, which plays the decks through the music player's output.
Item {
    id: dj
    property var st: ({})                 // dj.deck.state
    property var hints: ({})              // control → the key printed on its button
    property var help: []                 // the keys card
    property var list: ({})               // dj.deck.browse
    property bool listBusy: false
    property bool keysOpen: false
    property bool settingsOpen: false
    property var outs: ({})               // dj.deck.outputs, for the settings card
    property int seenMessage: -1
    property string message: ""
    property int frame: 0                 // goes up with each new state: the drawings repaint
    // Each deck's waveform (three bytes a point), kept as it comes in, and what song it's of.
    property var waves: [[], []]
    property var waveKeys: ["", ""]
    readonly property bool learning: !!(st.midi && st.midi.learning)
    readonly property color colorA: "#3FB6F2"
    readonly property color colorB: "#FF9F43"
    readonly property var hotColors: ["#E5484D", "#F76B15", "#FFC53D", "#46A758", "#12A594", "#3E63DD", "#8E4EC6", "#D6409F"]
    readonly property color panel: "#14161C"
    readonly property color well: "#1C1F27"
    readonly property color dark: "#12141A"

    function deck(i) { return st.decks && st.decks[i] ? st.decks[i] : ({}) }
    function deckColor(i) { return i === 0 ? colorA : colorB }
    function name(i) { return i === 0 ? "A" : "B" }
    function hint(cid) { return st.computer ? (hints[cid] || "") : "" }
    function bound(cid) { return !!(st.midi && st.midi.bound && st.midi.bound.indexOf(cid) >= 0) }
    // A button pressed or let go. While learning, pressing a control picks it for the controller instead.
    function press(cid, down) {
        if (learning) { if (down) pick(cid); return }
        core.callNow("dj.deck.press", { control: cid, down: down })
        poll()
    }
    function pick(cid) { core.callNow("dj.deck.midi.learn", { target: cid }); poll() }
    function set(cid, v) { if (!learning) core.callNow("dj.deck.set", { control: cid, value: v }) }
    function jog(i, turns) { core.callNow("dj.deck.jog", { deck: name(i), turns: turns }) }
    // A hot cue's colour at alpha a.
    function hotColor(k, a) {
        var h = hotColors[k]
        return Qt.rgba(parseInt(h.substr(1, 2), 16) / 255, parseInt(h.substr(3, 2), 16) / 255, parseInt(h.substr(5, 2), 16) / 255, a)
    }

    function poll() {
        var s = win.dev.deckDemo ? demo() : core.callNow("dj.deck.state", {})
        if (!s || !s.decks) return
        // The keys come back here after typing in the search box or closing a card.
        if (!activeFocus && !browser.typing && win.topKind === "djdeck" && win.openDialogs === 0 && !keysOpen && !settingsOpen) forceActiveFocus()
        st = s
        frame++
        if (seenMessage < 0) seenMessage = s.messageId
        else if (s.messageId !== seenMessage) {
            seenMessage = s.messageId
            if (s.message) { message = s.message; messageTimer.restart() }
        }
        for (var i = 0; i < 2; i++) fetchWave(i)
        var b = s.browse || {}
        if (!listBusy && (b.version !== list.version || b.tab !== list.tab)) loadList({})
        else if (list.items && b.selected !== list.selected) {
            var copy = Object.assign({}, list)
            copy.selected = b.selected
            list = copy
            browser.showRow(b.selected)
        }
    }
    // The part of a deck's waveform not here yet.
    function fetchWave(i) {
        if (win.dev.deckDemo) return
        var d = deck(i)
        var key = d.song ? d.song.id + ":" + d.rate : ""
        if (key !== waveKeys[i]) { waves[i] = []; waveKeys[i] = key }
        var have = waves[i].length / 3
        if (!d.song || d.waveSteps <= have) return
        var w = core.callNow("dj.deck.wave", { deck: name(i), from: have })
        if (!w || w.from !== have || !w.data) return
        var bytes = Qt.atob(w.data)
        var arr = waves[i]
        for (var k = 0; k < bytes.length; k++) arr.push(bytes.charCodeAt(k))
    }
    function loadList(p) {
        p.accountId = win.musicAccount
        listBusy = true
        core.call("dj.deck.browse", p, function(ok, r) {
            listBusy = false
            if (ok) list = r; else win.say(r.message)
        })
    }
    function load(i, song) { core.callNow("dj.deck.load", { deck: name(i), song: song }); poll() }

    // {"page": "djdeck", "deckDemo": true}: two songs on the decks as the core would show them, playing (nothing is
    // heard: the screens only), to see the deck's look.
    property var demoSongs: []
    property real demoT: 0
    function demo() {
        if (!demoSongs.length) {
            var r = core.callNow("music.songs", { accountId: win.musicAccount, sortBy: "name", start: 40, limit: 2 })
            demoSongs = r && r.items && r.items.length >= 2 ? r.items : [{ name: "Song A" }, { name: "Song B" }]
            for (var w = 0; w < 2; w++) {
                var arr = []
                for (var k = 0; k < 150 * 240; k++) {
                    var beat = (k % 70) < 8 ? 1 : 0.35
                    arr.push(Math.floor(200 * beat * (0.6 + 0.4 * Math.sin(k / 900 + w))), Math.floor(150 * (0.5 + 0.5 * Math.sin(k / 37))), Math.floor(90 + 60 * Math.sin(k / 11)))
                }
                waves[w] = arr
            }
            list = { tab: "sets", tabs: [{ id: "sets", title: "Sets" }, { id: "list", title: "DJ list (2)" }, { id: "all", title: "All songs" }],
                     styles: [{ id: "house", text: "House · 24" }, { id: "techno", text: "Techno · 12" }], style: "house",
                     tip: "Long blends: start the next track 16–32 beats before a phrase ends, swap the basses with the LOW knobs halfway, smooth crossfader.",
                     items: demoSongs.map(function(x, i) { return { song: x, bpm: 124 + i, energy: 0.4 + i * 0.3, onDeck: i } }), selected: 0, version: 0 }
        }
        demoT += 0.033
        function one(i, pos, bpm) {
            var d = { deck: i ? "B" : "A", song: demoSongs[i], title: demoSongs[i].name, subtitle: Theme.artistOf(demoSongs[i]), rate: 44100,
                      pos: pos, duration: 240, loaded: 240, clock: Theme.time(pos * 1000), remaining: "-" + Theme.time((240 - pos) * 1000),
                      angle: (pos / 1.8 * 360) % 360, playing: true, keylock: true, sync: i === 1, bpmText: bpm.toFixed(1), tempoText: i ? "-0.8%" : "+0.0%",
                      rangeText: "±8%", tempo: i ? -0.1 : 0, beat: 60 / bpm, phase: 0.1, cue: 32, hot: [32, 64.5, null, 96, null, null, 150, null],
                      looping: i === 0, loopIn: i === 0 ? pos - 1 : null, loopOut: i === 0 ? pos + 0.94 : null, loopText: "4", trim: 0, eqHi: 0, eqMid: -0.2,
                      eqLo: i ? -1 : 0, filter: i ? 0.3 : 0, fader: i ? 0.8 : 1, pfl: i === 1, vu: 0.5 + 0.3 * Math.abs(Math.sin(demoT * 7 + i)),
                      waveSteps: 36000, wavePerSec: 150, hotHeld: -1 }
            return d
        }
        return { open: true, computer: true, messageId: 0, message: "", output: "Built-in Audio Analog Stereo", decks: [one(0, 70 + demoT, 124), one(1, 41 + demoT, 124)],
                 crossfader: -0.2, quantize: true, curveText: "Smooth fade", master: 0.85, vuL: 0.6, vuR: 0.55, headphones: true, cueMix: 0.5, phones: 0.85,
                 midi: { devices: ["DDJ-FLX4"], mapping: "Pioneer DDJ-400 / DDJ-FLX4", learning: false, monitor: [] }, browse: { version: 0, tab: "sets", selected: 0 } }
    }

    Component.onCompleted: {
        core.callNow("dj.deck.open", { accountId: win.musicAccount })
        var k = core.callNow("dj.deck.keys", {})
        if (k) { hints = k.hints || {}; help = k.help || [] }
        if (core.startMidi) core.startMidi()
        poll()
        forceActiveFocus()
    }
    Component.onDestruction: {
        if (core.stopMidi) core.stopMidi()
        core.callNow("dj.deck.close", {})
    }
    Timer { interval: 33; repeat: true; running: true; onTriggered: dj.poll() }
    Timer { id: messageTimer; interval: 4000; onTriggered: dj.message = "" }

    // The keyboard plays the decks (the keys are printed on the buttons); typing in the search box is left alone.
    focus: true
    function keyName(e) {
        var k = e.key
        if (k >= Qt.Key_A && k <= Qt.Key_Z) return String.fromCharCode(k).toLowerCase()
        if (k >= Qt.Key_0 && k <= Qt.Key_9) return String.fromCharCode(k)
        if (k >= Qt.Key_F1 && k <= Qt.Key_F12) return "f" + (k - Qt.Key_F1 + 1)
        var named = {}
        named[Qt.Key_Semicolon] = ";"; named[Qt.Key_Colon] = ";"; named[Qt.Key_Comma] = ","; named[Qt.Key_Less] = ","
        named[Qt.Key_Period] = "."; named[Qt.Key_Greater] = "."; named[Qt.Key_Slash] = "/"; named[Qt.Key_Question] = "/"
        named[Qt.Key_Space] = "space"; named[Qt.Key_Return] = "enter"; named[Qt.Key_Enter] = "enter"
        named[Qt.Key_Left] = "left"; named[Qt.Key_Right] = "right"; named[Qt.Key_Up] = "up"; named[Qt.Key_Down] = "down"
        return named[k] || ""
    }
    function key(e, down) {
        if (browser.typing || (e.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))) return
        var n = keyName(e)
        if (!n) return
        e.accepted = true
        if (e.isAutoRepeat) return
        var r = core.callNow("dj.deck.key", { key: n, down: down, shift: !!(e.modifiers & Qt.ShiftModifier) })
        if (r && r.help === true) keysOpen = !keysOpen
        poll()
    }
    Keys.onPressed: function(e) { dj.key(e, true) }
    Keys.onReleased: function(e) { dj.key(e, false) }

    Rectangle { anchors.fill: parent; color: "#0B0C10" }
    MouseArea { anchors.fill: parent; onPressed: function(m) { dj.forceActiveFocus(); m.accepted = false } }

    // ---------------------------------------------------------------- the top row

    Row {
        id: top
        x: 8
        y: 8
        height: 44
        spacing: 10
        HeaderButton { icon: "back"; tip: "Back"; anchors.verticalCenter: parent.verticalCenter; onClicked: win.back() }
        Text { text: "DJ Deck"; color: Theme.text; font.pixelSize: 20; font.weight: Font.Bold; anchors.verticalCenter: parent.verticalCenter }
        Text { text: dj.st.output || ""; color: Theme.dim; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter }
    }
    Row {
        anchors { right: parent.right; rightMargin: 10; verticalCenter: top.verticalCenter }
        spacing: 6
        DeckChip { text: "Quantize"; on: !!dj.st.quantize; cid: "mix.quantize" }
        DeckChip { text: dj.st.curveText || "Smooth fade"; on: !!dj.st.sharpCurve; cid: "mix.curve" }
        DeckChip {
            readonly property var devices: dj.st.midi ? dj.st.midi.devices || [] : []
            text: dj.learning ? "Learning…" : devices.length ? devices[0] : "No controller"
            on: dj.learning || devices.length > 0
            onTapped: core.callNow("dj.deck.midi.learn", { on: !dj.learning })
        }
        HeaderButton { icon: "keyboard"; tip: "Keyboard keys"; size: 36; iconSize: 19; onClicked: dj.keysOpen = true }
        HeaderButton { icon: "settings"; tip: "DJ Deck settings"; size: 36; iconSize: 19; onClicked: { dj.outs = core.callNow("dj.deck.outputs", {}) || {}; dj.settingsOpen = true } }
    }
    Rectangle {
        id: learnBar
        anchors { left: parent.left; right: parent.right; top: top.bottom; topMargin: 6 }
        height: dj.learning ? learnText.implicitHeight + 12 : 0
        visible: dj.learning
        color: "#FFC53D"
        Text { id: learnText; x: 16; anchors.verticalCenter: parent.verticalCenter; text: dj.st.midi ? dj.st.midi.learnText || "" : ""; color: "black"; font.pixelSize: 13; font.weight: Font.DemiBold }
    }

    // ---------------------------------------------------------------- the decks and the mixer

    Item {
        id: body
        anchors { left: parent.left; right: parent.right; top: learnBar.bottom; bottom: parent.bottom; margins: 10; topMargin: 8 }
        // Sized from the window: taller waveforms and bigger platters on a big screen, all of it still fitting (with
        // room for the songs) on a laptop.
        readonly property real waveH: Math.max(52, Math.min(120, height * 0.10))
        readonly property real mixerW: Math.max(256, Math.min(340, width * 0.2))
        readonly property real deckW: (width - mixerW - 16) / 2
        readonly property real platter: { var p = Math.min(deckW - 62 - 330, height * 0.34, 300); return p < 100 ? 0 : p }
        readonly property real deckH: Math.max(platter + 70, Math.min(330, height - waveH * 2 - 150))
        Column {
            anchors.fill: parent
            spacing: 4
            ZoomWave { i: 0; width: parent.width; height: body.waveH }
            ZoomWave { i: 1; width: parent.width; height: body.waveH }
            Item { width: 1; height: 4 }
            Row {
                width: parent.width
                height: body.deckH
                spacing: 8
                DeckPanel { i: 0; width: body.deckW; height: parent.height; platter: body.platter }
                Mixer { width: body.mixerW; height: parent.height }
                DeckPanel { i: 1; width: body.deckW; height: parent.height; platter: body.platter }
            }
            Item { width: 1; height: 4 }
            Browser { id: browser; width: parent.width; height: Math.max(120, body.height - body.waveH * 2 - body.deckH - 24) }
        }
    }

    // A message from the core, at the top for four seconds.
    Rectangle {
        visible: dj.message !== ""
        anchors.horizontalCenter: parent.horizontalCenter
        y: 60
        width: Math.min(parent.width - 48, messageText.implicitWidth + 32)
        height: messageText.implicitHeight + 20
        radius: 10
        color: "#EE2A2D36"
        Text { id: messageText; anchors.centerIn: parent; width: Math.min(implicitWidth, dj.width - 80); text: dj.message; color: "white"; font.pixelSize: 14; wrapMode: Text.WordWrap }
        MouseArea { anchors.fill: parent; onClicked: dj.message = "" }
    }

    // ---------------------------------------------------------------- the cards

    GlassDialog {
        title: "Keyboard"
        text: "Left hand plays deck A, right hand deck B. The keys are also printed on the buttons."
        isOpen: dj.keysOpen
        panelWidth: 560
        onIsOpenChanged: { dj.keysOpen = isOpen; if (!isOpen) dj.forceActiveFocus() }
        Repeater {
            model: dj.help
            Row {
                spacing: 12
                Text { width: 170; text: modelData[0]; color: Theme.text; font.pixelSize: 13; font.family: "monospace"; font.weight: Font.Bold }
                Text { width: 330; text: modelData[1]; color: Theme.dim; font.pixelSize: 13; wrapMode: Text.WordWrap }
            }
        }
        buttons: PillButton { text: "Close"; kind: "secondary"; onClicked: dj.keysOpen = false }
    }
    GlassDialog {
        title: "DJ Deck"
        isOpen: dj.settingsOpen
        panelWidth: 560
        onIsOpenChanged: { dj.settingsOpen = isOpen; if (!isOpen) dj.forceActiveFocus() }
        Text { text: "Sound output"; color: Theme.text; font.pixelSize: 14; font.weight: Font.Bold }
        Text { width: parent.width; text: (dj.outs.output || "The system's output") + ": the decks play through the same output as the music."; color: Theme.dim; font.pixelSize: 12; wrapMode: Text.WordWrap }
        Text { text: "Headphones (for cueing)"; color: Theme.text; font.pixelSize: 14; font.weight: Font.Bold }
        Text { width: parent.width; text: "A second sound device for your headphones: the CUE buttons send a deck there before the crowd hears it."; color: Theme.dim; font.pixelSize: 12; wrapMode: Text.WordWrap }
        Flow {
            width: parent.width
            spacing: 6
            Chip { label: "None"; small: true; selected: !dj.outs.cueDevice; onClicked: dj.outs = core.callNow("dj.deck.headphones", { id: "" }) || dj.outs }
            Repeater {
                model: dj.outs.outputs || []
                Chip { label: modelData.name; small: true; selected: dj.outs.cueDevice === modelData.id; onClicked: dj.outs = core.callNow("dj.deck.headphones", { id: modelData.id }) || dj.outs }
            }
        }
        Text { text: "Controller"; color: Theme.text; font.pixelSize: 14; font.weight: Font.Bold }
        Text {
            width: parent.width
            readonly property var devices: dj.st.midi ? dj.st.midi.devices || [] : []
            text: devices.length ? "Connected: " + devices.join(", ") + "\nMapping: " + dj.st.midi.mapping
                                 : "No DJ controller found. Plug one in over USB (Pioneer DDJ-400 and DDJ-FLX4 work straight away; others with Learn)."
            color: Theme.dim; font.pixelSize: 12; wrapMode: Text.WordWrap
        }
        Row {
            spacing: 8
            PillButton { text: "Use DDJ-400/FLX4 mapping"; kind: "secondary"; onClicked: core.callNow("dj.deck.midi.preset", { name: "pioneer400" }) }
            PillButton { text: "Undo learned"; kind: "secondary"; onClicked: core.callNow("dj.deck.midi.preset", { name: "clear" }) }
        }
        Text { text: "Controller messages"; color: Theme.text; font.pixelSize: 13; font.weight: Font.Bold }
        Rectangle {
            width: parent.width
            height: 120
            radius: 8
            color: "#0B0C10"
            clip: true
            Column {
                x: 8; y: 6
                width: parent.width - 16
                readonly property var lines: dj.st.midi ? dj.st.midi.monitor || [] : []
                Text { visible: parent.lines.length === 0; text: "Move something on the controller to see it here."; color: Theme.dim; font.pixelSize: 11 }
                Repeater { model: parent.lines.slice(-8); Text { text: modelData; color: Theme.dim; font.pixelSize: 11; font.family: "monospace" } }
            }
        }
        buttons: PillButton { text: "Done"; onClicked: dj.settingsOpen = false }
    }

    // ---------------------------------------------------------------- pieces

    // A chip in the top row (quantize, the crossfader curve, the controller).
    component DeckChip: Rectangle {
        id: chip
        property string text: ""
        property bool on: false
        property string cid: ""
        signal tapped()
        height: 28
        width: chipText.implicitWidth + 24
        radius: 14
        color: on ? Theme.accent : dj.well
        border.width: dj.learning && cid !== "" ? 2 : 0
        border.color: dj.st.midi && dj.st.midi.learnTarget === cid ? "#FFC53D" : dj.bound(cid) ? "#B346A758" : "#40FFFFFF"
        Text { id: chipText; anchors.centerIn: parent; text: chip.text; color: chip.on ? "black" : Theme.dim; font.pixelSize: 12; font.weight: Font.DemiBold }
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                if (chip.cid === "") chip.tapped()
                else if (dj.learning) dj.pick(chip.cid)
                else { dj.press(chip.cid, true); dj.press(chip.cid, false) }
            }
        }
    }

    // The key that does a control, printed small in a corner.
    component KeyHint: Rectangle {
        property string cid: ""
        readonly property string k: dj.hint(cid)
        visible: k !== ""
        width: hintText.implicitWidth + 6
        height: hintText.implicitHeight
        radius: 3
        color: "#73000000"
        Text { id: hintText; anchors.centerIn: parent; text: parent.k; color: "#BFFFFFFF"; font.pixelSize: 9; font.weight: Font.Bold; font.family: "monospace" }
    }

    // The outline every control gets while learning: yellow for the one picked, green for ones bound.
    component LearnEdge: Rectangle {
        property string cid: ""
        anchors.fill: parent
        anchors.margins: -2
        radius: 6
        color: "transparent"
        visible: dj.learning && cid !== ""
        border.width: 2
        border.color: dj.st.midi && dj.st.midi.learnTarget === cid ? "#FFC53D" : dj.bound(cid) ? "#B346A758" : "#40FFFFFF"
    }

    // A button that acts on press and release (cue and hot cues play while held), lit when its function is on.
    component DeckButton: Item {
        id: btn
        property string label: ""
        property string icon: ""
        property string cid: ""
        property bool lit: false
        property color color: Theme.accent
        property int fontSize: 12
        Rectangle {
            anchors.fill: parent
            radius: 8
            color: btn.lit ? btn.color : area.pressed ? Qt.rgba(btn.color.r, btn.color.g, btn.color.b, 0.35) : dj.well
            border.width: btn.lit ? 0 : 1
            border.color: Qt.rgba(btn.color.r, btn.color.g, btn.color.b, 0.35)
        }
        Icon { visible: btn.icon !== ""; anchors.centerIn: parent; name: btn.icon; size: 22; color: btn.lit ? "black" : Theme.text }
        Text { visible: btn.icon === ""; anchors.centerIn: parent; text: btn.label; color: btn.lit ? "black" : Theme.text; font.pixelSize: btn.fontSize; font.weight: Font.Bold }
        KeyHint { cid: btn.cid; anchors.top: parent.top; anchors.right: parent.right; anchors.margins: 2; visible: k !== "" && btn.width >= (btn.icon !== "" ? 48 : 30 + btn.label.length * 8) }
        LearnEdge { cid: btn.cid }
        MouseArea {
            id: area
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onPressed: dj.press(btn.cid, true)
            onReleased: dj.press(btn.cid, false)
            onCanceled: dj.press(btn.cid, false)
        }
    }

    // A knob: drag up or down (or turn the wheel) to change it, double-click to put it back. value 0..1; bipolar
    // knobs light from the middle.
    component Knob: Item {
        id: knob
        property real value: 0.5
        property bool bipolar: true
        property string label: ""
        property string cid: ""
        property real size: 32
        property color color: Theme.accent
        property real resetTo: 0.5
        signal changed(real v)
        width: Math.max(size, knobLabel.implicitWidth)
        height: size + knobLabel.implicitHeight + 2
        Canvas {
            id: dial
            width: knob.size
            height: knob.size
            anchors.horizontalCenter: parent.horizontalCenter
            property real v: knob.value
            onVChanged: requestPaint()
            onPaint: {
                var c = getContext("2d")
                c.reset()
                var r = width / 2, cx = r, cy = r
                var a0 = Math.PI * 0.75, span = Math.PI * 1.5
                c.lineWidth = Math.max(2, r * 0.16)
                c.lineCap = "round"
                c.strokeStyle = "#2A2E38"
                c.beginPath(); c.arc(cx, cy, r - c.lineWidth, a0, a0 + span); c.stroke()
                c.strokeStyle = knob.color
                c.beginPath()
                var from = knob.bipolar ? a0 + span / 2 : a0, to = a0 + span * Math.max(0, Math.min(1, v))
                c.arc(cx, cy, r - c.lineWidth, Math.min(from, to), Math.max(from, to))
                c.stroke()
                c.fillStyle = "#1C1F27"
                c.beginPath(); c.arc(cx, cy, r * 0.62, 0, Math.PI * 2); c.fill()
                c.strokeStyle = "#F5F5F7"
                c.lineWidth = Math.max(1.5, r * 0.1)
                c.beginPath(); c.moveTo(cx + Math.cos(to) * r * 0.2, cy + Math.sin(to) * r * 0.2)
                c.lineTo(cx + Math.cos(to) * r * 0.58, cy + Math.sin(to) * r * 0.58); c.stroke()
            }
            LearnEdge { cid: knob.cid; radius: width / 2 }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.SizeVerCursor
                property real startY: 0
                property real startV: 0
                onPressed: function(m) { if (dj.learning) { dj.pick(knob.cid); return } startY = m.y; startV = knob.value }
                onPositionChanged: function(m) { if (!dj.learning && pressed) knob.changed(Math.max(0, Math.min(1, startV + (startY - m.y) / 150))) }
                onDoubleClicked: knob.changed(knob.resetTo)
                onWheel: function(w) { knob.changed(Math.max(0, Math.min(1, knob.value + (w.angleDelta.y > 0 ? 0.03 : -0.03)))) }
            }
        }
        Text { id: knobLabel; anchors.top: dial.bottom; anchors.topMargin: 2; anchors.horizontalCenter: parent.horizontalCenter; text: knob.label; color: Theme.dim; font.pixelSize: 9; font.weight: Font.Bold }
    }

    // A fader, upright or across. value 0..1 (up and right are 1); double-click puts it back.
    component Fader: Item {
        id: fader
        property real value: 0
        property bool across: false
        property bool center: false
        property string cid: ""
        property color color: Theme.accent
        property real resetTo: 1
        signal changed(real v)
        Rectangle {
            anchors.centerIn: parent
            width: fader.across ? parent.width : 4
            height: fader.across ? 4 : parent.height
            radius: 2
            color: "#2A2E38"
        }
        Rectangle {
            visible: fader.center
            anchors.centerIn: parent
            width: fader.across ? 2 : 14
            height: fader.across ? 14 : 2
            color: "#55FFFFFF"
        }
        Rectangle {
            id: thumb
            width: fader.across ? 16 : Math.min(parent.width, 34)
            height: fader.across ? Math.min(parent.height, 26) : 16
            radius: 4
            color: fader.color
            x: fader.across ? (parent.width - width) * Math.max(0, Math.min(1, fader.value)) : (parent.width - width) / 2
            y: fader.across ? (parent.height - height) / 2 : (parent.height - height) * (1 - Math.max(0, Math.min(1, fader.value)))
            Rectangle { anchors.centerIn: parent; width: fader.across ? 2 : parent.width - 8; height: fader.across ? parent.height - 8 : 2; color: "#99000000" }
        }
        LearnEdge { cid: fader.cid }
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            function at(m) {
                return fader.across ? Math.max(0, Math.min(1, (m.x - thumb.width / 2) / Math.max(1, fader.width - thumb.width)))
                                    : Math.max(0, Math.min(1, 1 - (m.y - thumb.height / 2) / Math.max(1, fader.height - thumb.height)))
            }
            onPressed: function(m) { if (dj.learning) { dj.pick(fader.cid); return } fader.changed(at(m)) }
            onPositionChanged: function(m) { if (!dj.learning && pressed) fader.changed(at(m)) }
            onDoubleClicked: fader.changed(fader.resetTo)
        }
    }

    // A level meter, green to red.
    component Meter: Rectangle {
        property real level: 0
        radius: 3
        color: "#0B0C10"
        clip: true
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: parent.height * Math.min(1, Math.sqrt(Math.max(0, parent.level)))
            radius: 3
            gradient: Gradient {
                GradientStop { position: 0; color: "#E5484D" }
                GradientStop { position: 0.25; color: "#FFC53D" }
                GradientStop { position: 0.5; color: "#46A758" }
                GradientStop { position: 1; color: "#46A758" }
            }
        }
    }

    // The deck's letter, in its colour.
    component DeckTag: Rectangle {
        property int i: 0
        width: tagText.implicitWidth + 12
        height: tagText.implicitHeight + 2
        radius: 4
        color: dj.deckColor(i)
        Text { id: tagText; anchors.centerIn: parent; text: dj.name(parent.i); color: "black"; font.pixelSize: 11; font.weight: Font.Black }
    }

    // A deck's song scrolling past its playhead: bass, mids and highs, the beat grid (a brighter line every four), the
    // cue and hot cues, the loop. Dragging it moves the song like pushing a record.
    component ZoomWave: Rectangle {
        id: zw
        property int i: 0
        radius: 8
        color: dj.dark
        clip: true
        Canvas {
            id: wc
            anchors.fill: parent
            property int f: dj.frame
            onFChanged: requestPaint()
            onPaint: {
                var c = getContext("2d")
                c.reset()
                var d = dj.deck(zw.i)
                if (!d.song) return
                var w = width, h = height, mid = h / 2
                var span = 12                    // seconds across the view
                var perPx = span / w
                var start = d.pos - w / 2 * perPx
                var col = dj.deckColor(zw.i)
                if (d.loopIn !== null && d.loopIn !== undefined && d.loopOut !== null && d.loopOut !== undefined) {
                    var x0 = (d.loopIn - start) / perPx, x1 = (d.loopOut - start) / perPx
                    c.fillStyle = Qt.rgba(col.r, col.g, col.b, d.looping ? 0.22 : 0.08)
                    c.fillRect(x0, 0, x1 - x0, h)
                }
                // Three filled outlines, two pixels a point, the loudest steps under each.
                var wave = dj.waves[zw.i]
                var steps = wave.length / 3, ps = d.wavePerSec || 150
                var n = Math.floor(w / 2) + 2
                var env = [[], [], []]
                for (var k = 0; k < n; k++) {
                    var s0 = Math.floor((start + k * 2 * perPx) * ps), s1 = Math.max(s0 + 1, Math.floor((start + (k + 1) * 2 * perPx) * ps))
                    var lo = 0, md = 0, hi = 0
                    for (var s = Math.max(0, s0); s < Math.min(steps, s1); s++) {
                        lo = Math.max(lo, wave[s * 3]); md = Math.max(md, wave[s * 3 + 1]); hi = Math.max(hi, wave[s * 3 + 2])
                    }
                    env[0].push(lo / 255 * mid * 0.98); env[1].push(md / 255 * mid * 0.8); env[2].push(hi / 255 * mid * 0.55)
                }
                var colors = ["rgba(46,107,255,0.92)", "rgba(255,164,58,0.92)", "rgba(255,255,255,0.85)"]
                for (var b = 0; b < 3; b++) {
                    c.fillStyle = colors[b]
                    c.beginPath()
                    c.moveTo(0, mid - env[b][0])
                    for (var p = 1; p < n; p++) c.lineTo(p * 2, mid - env[b][p])
                    for (var q = n - 1; q >= 0; q--) c.lineTo(q * 2, mid + env[b][q])
                    c.closePath()
                    c.fill()
                }
                // What's been played is dimmer.
                c.fillStyle = "rgba(18,20,26,0.45)"
                c.fillRect(0, 0, w / 2, h)
                if (d.beat > 0) {
                    var beat = Math.ceil((start - d.phase) / d.beat)
                    for (;;) {
                        var bx = (d.phase + beat * d.beat - start) / perPx
                        if (bx > w) break
                        var bar = ((beat % 4) + 4) % 4 === 0
                        c.fillStyle = bar ? "rgba(255,255,255,0.5)" : "rgba(255,255,255,0.18)"
                        c.fillRect(bx, 0, bar ? 1.6 : 1, bar ? h : h * 0.18)
                        if (!bar) c.fillRect(bx, h * 0.82, 1, h * 0.18)
                        beat++
                    }
                }
                function marker(at, color) {
                    var mx = (at - start) / perPx
                    if (mx < -4 || mx > w + 4) return
                    c.fillStyle = color
                    c.fillRect(mx - 1, 0, 2, h)
                    c.beginPath(); c.arc(mx, 5, 4, 0, Math.PI * 2); c.fill()
                }
                marker(d.cue, "rgba(255,255,255,0.8)")
                for (var hc = 0; hc < 8; hc++) if (d.hot && d.hot[hc] !== null && d.hot[hc] !== undefined) marker(d.hot[hc], dj.hotColors[hc])
                c.fillStyle = col
                c.fillRect(w / 2 - 1.25, 0, 2.5, h)
                if (d.loading && d.duration > 0) {
                    var lx = Math.max(0, (d.loaded - start) / perPx)
                    if (lx < w) { c.fillStyle = "rgba(0,0,0,0.35)"; c.fillRect(lx, 0, w - lx, h) }
                }
            }
        }
        DeckTag { i: zw.i; x: 6; y: 6 }
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.OpenHandCursor
            property real last: 0
            onPressed: function(m) { if (!dj.deck(zw.i).song) return; last = m.x; dj.press(dj.name(zw.i) + ".jogTouch", true) }
            onPositionChanged: function(m) {
                if (!pressed) return
                var dx = m.x - last
                last = m.x
                dj.jog(zw.i, -dx * (12 / zw.width) / 1.8)
            }
            onReleased: dj.press(dj.name(zw.i) + ".jogTouch", false)
            onCanceled: dj.press(dj.name(zw.i) + ".jogTouch", false)
        }
    }

    // The whole song small: where the deck is, the cue points, what's still loading. Click to jump.
    component Overview: Rectangle {
        id: ov
        property int i: 0
        radius: 6
        color: dj.dark
        clip: true
        Canvas {
            anchors.fill: parent
            property int f: dj.frame
            onFChanged: requestPaint()
            onPaint: {
                var c = getContext("2d")
                c.reset()
                var d = dj.deck(ov.i)
                if (!d.song || !(d.duration > 0)) return
                var w = width, h = height, mid = h / 2
                var wave = dj.waves[ov.i], steps = wave.length / 3, ps = d.wavePerSec || 150
                var all = d.duration * ps
                var n = Math.floor(w / 2) + 1
                var lo = [], md = []
                for (var k = 0; k < n; k++) {
                    var s0 = Math.floor(k * 2 / w * all), s1 = Math.max(s0 + 1, Math.floor((k + 1) * 2 / w * all))
                    var a = 0, b = 0
                    for (var s = s0; s < Math.min(steps, s1); s++) { a = Math.max(a, wave[s * 3]); b = Math.max(b, wave[s * 3 + 1]) }
                    lo.push(a / 255 * mid); md.push(b / 255 * mid * 0.7)
                }
                var bands = [[lo, "rgba(46,107,255,0.9)"], [md, "rgba(255,164,58,0.75)"]]
                for (var bi = 0; bi < 2; bi++) {
                    var e = bands[bi][0]
                    c.fillStyle = bands[bi][1]
                    c.beginPath()
                    c.moveTo(0, mid - e[0])
                    for (var p = 1; p < n; p++) c.lineTo(p * 2, mid - e[p])
                    for (var q = n - 1; q >= 0; q--) c.lineTo(q * 2, mid + e[q])
                    c.closePath()
                    c.fill()
                }
                var px = d.pos / d.duration * w
                c.fillStyle = "rgba(18,20,26,0.5)"
                c.fillRect(0, 0, px, h)
                for (var hc = 0; hc < 8; hc++) if (d.hot && d.hot[hc] !== null && d.hot[hc] !== undefined) {
                    c.fillStyle = dj.hotColors[hc]
                    c.fillRect(d.hot[hc] / d.duration * w, 0, 1.5, h)
                }
                c.fillStyle = "rgba(255,255,255,0.7)"
                c.fillRect(d.cue / d.duration * w, 0, 1, h)
                if (d.loading) { var lx = d.loaded / d.duration * w; c.fillStyle = "rgba(0,0,0,0.5)"; c.fillRect(lx, 0, w - lx, h) }
                c.fillStyle = dj.deckColor(ov.i)
                c.fillRect(px - 1, 0, 2, h)
            }
        }
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: function(m) { dj.set(dj.name(ov.i) + ".seek", m.x / ov.width) }
        }
    }

    // The platter: the song's cover on a record, turning with the music; touch and turn it to scratch.
    component Platter: Item {
        id: pl
        property int i: 0
        readonly property var d: dj.deck(i)
        Rectangle { anchors.fill: parent; radius: width / 2; color: "#0E0F13" }
        Cover {
            anchors.fill: parent
            anchors.margins: parent.width * 0.06
            round: true
            visible: !!pl.d.song
            source: pl.d.song ? Theme.image(pl.d.song) : ""
            rotation: pl.d.angle || 0
        }
        // The grooves don't move (a record's grooves look still while it turns), so they're drawn once.
        Canvas {
            anchors.fill: parent
            onWidthChanged: requestPaint()
            onPaint: {
                var c = getContext("2d")
                c.reset()
                var r = width / 2
                var rr = r * 0.93, k = 0
                c.lineWidth = 1.2
                while (rr > r * 0.32) {
                    c.strokeStyle = k % 9 === 0 ? "rgba(0,0,0,0.18)" : "rgba(0,0,0,0.06)"
                    c.beginPath(); c.arc(r, r, rr, 0, Math.PI * 2); c.stroke()
                    rr -= Math.max(r * 0.014, 2.4)
                    k++
                }
                c.strokeStyle = "rgba(0,0,0,0.6)"
                c.lineWidth = r * 0.06
                c.beginPath(); c.arc(r, r, r * 0.97, 0, Math.PI * 2); c.stroke()
                c.fillStyle = "#0B0B0D"
                c.beginPath(); c.arc(r, r, r * 0.05, 0, Math.PI * 2); c.fill()
            }
        }
        // A marker on the rim turning with the song (the "sticker" DJs watch).
        Item {
            anchors.fill: parent
            rotation: pl.d.angle || 0
            Rectangle { x: parent.width / 2 - width / 2; y: parent.height * 0.04; width: Math.max(3, parent.width * 0.045); height: parent.height * 0.16 * 0.5; radius: width / 2; color: dj.deckColor(pl.i) }
        }
        Rectangle { anchors.fill: parent; radius: width / 2; color: "transparent"; visible: !!pl.d.touching; border.width: parent.width * 0.015; border.color: Qt.rgba(dj.deckColor(pl.i).r, dj.deckColor(pl.i).g, dj.deckColor(pl.i).b, 0.5) }
        LearnEdge { cid: dj.name(pl.i) + ".jog"; radius: width / 2 }
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.OpenHandCursor
            property real last: 0
            function angle(m) { return Math.atan2(m.y - height / 2, m.x - width / 2) }
            onPressed: function(m) {
                if (dj.learning) { dj.pick(dj.name(pl.i) + ".jog"); return }
                if (!pl.d.song) return
                last = angle(m)
                dj.press(dj.name(pl.i) + ".jogTouch", true)
            }
            onPositionChanged: function(m) {
                if (!pressed || dj.learning) return
                var a = angle(m), da = a - last
                if (da > Math.PI) da -= 2 * Math.PI
                if (da < -Math.PI) da += 2 * Math.PI
                last = a
                dj.jog(pl.i, da / (2 * Math.PI))
            }
            onReleased: if (!dj.learning) dj.press(dj.name(pl.i) + ".jogTouch", false)
            onCanceled: if (!dj.learning) dj.press(dj.name(pl.i) + ".jogTouch", false)
        }
    }

    // One deck: the platter and tempo fader on the outside (deck B mirrors deck A), the song, the transport, the hot
    // cues and the loops.
    component DeckPanel: Rectangle {
        id: dp
        property int i: 0
        property real platter: 0
        readonly property var d: dj.deck(i)
        readonly property string n: dj.name(i)
        readonly property color col: dj.deckColor(i)
        radius: 12
        color: dj.panel
        border.width: 1
        border.color: Qt.rgba(col.r, col.g, col.b, 0.25)
        Row {
            id: side
            x: dp.i === 0 ? 10 : dp.width - width - 10
            anchors.verticalCenter: parent.verticalCenter
            height: parent.height - 20
            spacing: 4
            layoutDirection: dp.i === 0 ? Qt.LeftToRight : Qt.RightToLeft
            Platter { i: dp.i; visible: dp.platter > 0; width: dp.platter; height: dp.platter; anchors.verticalCenter: parent.verticalCenter }
            // The tempo fader: up and down in the middle of its range (down = faster, like Pioneer decks).
            Column {
                width: 52
                height: parent.height
                spacing: 2
                Text { anchors.horizontalCenter: parent.horizontalCenter; text: "TEMPO"; color: Theme.dim; font.pixelSize: 9; font.weight: Font.Bold }
                Fader {
                    width: 40
                    height: parent.height - 64
                    anchors.horizontalCenter: parent.horizontalCenter
                    value: (1 - Math.max(-1, Math.min(1, dp.d.tempo || 0))) / 2
                    center: true
                    cid: dp.n + ".tempo"
                    color: dp.col
                    resetTo: 0.5
                    onChanged: function(v) { dj.set(dp.n + ".tempo", 1 - v * 2) }
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: dp.d.rangeText || "±8%"
                    color: Theme.dim
                    font.pixelSize: 11
                    MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; onClicked: { dj.press(dp.n + ".range", true); dj.press(dp.n + ".range", false) } }
                }
                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 4
                    DeckButton { width: 22; height: 22; label: "–"; cid: dp.n + ".tempoDown"; color: dp.col }
                    DeckButton { width: 22; height: 22; label: "+"; cid: dp.n + ".tempoUp"; color: dp.col }
                }
            }
        }
        Column {
            anchors { top: parent.top; bottom: parent.bottom; margins: 10 }
            x: dp.i === 0 ? side.x + side.width + 10 : 10
            width: dp.width - side.width - 30
            spacing: 6
            // The song: cover, title, artist (or loading, or what to do), BPM and tempo.
            Row {
                width: parent.width
                spacing: 10
                Cover { width: 48; height: 48; radius: 6; source: dp.d.song ? Theme.image(dp.d.song) : "" }
                Column {
                    width: parent.width - 48 - bpmCol.width - 20
                    anchors.verticalCenter: parent.verticalCenter
                    Text { width: parent.width; text: dp.d.title || "Load a song"; color: dp.d.song ? Theme.text : Theme.dim; font.pixelSize: 15; font.weight: Font.DemiBold; elide: Text.ElideRight }
                    Text { width: parent.width; text: dp.d.subtitle || ""; color: dp.d.error ? "#E5484D" : Theme.dim; font.pixelSize: 12; elide: Text.ElideRight }
                }
                Column {
                    id: bpmCol
                    anchors.verticalCenter: parent.verticalCenter
                    Text { anchors.right: parent.right; text: dp.d.bpmText || "— BPM"; color: dp.d.sync ? dp.col : Theme.text; font.pixelSize: 20; font.weight: Font.Bold; font.family: "monospace" }
                    Text { anchors.right: parent.right; text: (dp.d.tempoText || "+0.0%") + "  " + (dp.d.rangeText || "").replace("%", ""); color: Theme.dim; font.pixelSize: 11; font.family: "monospace" }
                }
            }
            Item {
                width: parent.width
                height: 16
                Text { text: dp.d.clock || "0:00"; color: Theme.text; font.pixelSize: 12; font.family: "monospace" }
                Text { anchors.horizontalCenter: parent.horizontalCenter; visible: !!dp.d.looping; text: "LOOP " + (dp.d.loopText || ""); color: dp.col; font.pixelSize: 11; font.weight: Font.Bold }
                Text { anchors.right: parent.right; text: dp.d.remaining || "-0:00"; color: Theme.dim; font.pixelSize: 12; font.family: "monospace" }
            }
            Overview { i: dp.i; width: parent.width; height: 34 }
            Item { width: 1; height: Math.max(0, dp.height - 20 - 48 - 16 - 34 - 44 - 74 - 32 - 6 * 7) }
            Row {
                width: parent.width
                height: 44
                spacing: 8
                readonly property real unit: (width - 24) / 4.1
                DeckButton { width: parent.unit; height: 44; label: "CUE"; cid: dp.n + ".cue"; lit: !!dp.d.cueHeld || (dp.d.hotHeld >= 0); color: "#FFC53D" }
                DeckButton { width: parent.unit * 1.3; height: 44; icon: dp.d.playing ? "pause" : "play"; cid: dp.n + ".play"; lit: !!dp.d.playing; color: "#46A758" }
                DeckButton { width: parent.unit; height: 44; label: "SYNC"; cid: dp.n + ".sync"; lit: !!dp.d.sync; color: dp.col }
                DeckButton { width: parent.unit * 0.8; height: 44; label: "KEY"; cid: dp.n + ".keylock"; lit: !!dp.d.keylock; color: dp.col }
            }
            // Hot cues: an empty pad sets one, a set one jumps there (held for a second it clears).
            Grid {
                width: parent.width
                columns: 4
                spacing: 6
                Repeater {
                    model: 8
                    Rectangle {
                        id: pad
                        readonly property bool isSet: !!dp.d.hot && dp.d.hot[index] !== null && dp.d.hot[index] !== undefined
                        readonly property string cid: dp.n + ".hot" + (index + 1)
                        width: (parent.width - 18) / 4
                        height: 34
                        radius: 6
                        color: isSet ? dj.hotColor(index, padArea.pressed ? 1 : 0.75) : dj.well
                        border.width: isSet ? 0 : 1
                        border.color: dj.hotColor(index, 0.4)
                        Text { anchors.centerIn: parent; text: index + 1; color: pad.isSet ? "black" : Theme.dim; font.pixelSize: 13; font.weight: Font.Bold }
                        KeyHint { cid: pad.cid; anchors.top: parent.top; anchors.right: parent.right; anchors.margins: 2; visible: k !== "" && pad.width >= 46 }
                        LearnEdge { cid: pad.cid }
                        MouseArea {
                            id: padArea
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            property double at: 0
                            property bool wasSet: false
                            onPressed: { at = Date.now(); wasSet = pad.isSet; dj.press(pad.cid, true) }
                            onReleased: {
                                dj.press(pad.cid, false)
                                if (!dj.learning && wasSet && Date.now() - at > 900) { dj.press(pad.cid + ".clear", true); dj.press(pad.cid + ".clear", false) }
                            }
                            onCanceled: dj.press(pad.cid, false)
                        }
                    }
                }
            }
            Row {
                width: parent.width
                height: 32
                spacing: 6
                readonly property real unit: (width - 36) / 6.2
                DeckButton { width: parent.unit * 0.8; height: 32; label: "IN"; cid: dp.n + ".loopIn"; color: dp.col }
                DeckButton { width: parent.unit * 0.8; height: 32; label: "OUT"; cid: dp.n + ".loopOut"; color: dp.col }
                DeckButton { width: parent.unit * 0.7; height: 32; label: "½"; cid: dp.n + ".loopHalf"; color: dp.col }
                DeckButton { width: parent.unit * 1.4; height: 32; label: "LOOP " + (dp.d.loopText || "4"); cid: dp.n + ".loop"; lit: !!dp.d.looping; color: dp.col }
                DeckButton { width: parent.unit * 0.7; height: 32; label: "×2"; cid: dp.n + ".loopDouble"; color: dp.col }
                DeckButton { width: parent.unit * 0.9; height: 32; icon: "rewind"; cid: dp.n + ".jumpBack"; color: dp.col }
                DeckButton { width: parent.unit * 0.9; height: 32; icon: "forward"; cid: dp.n + ".jumpFwd"; color: dp.col }
            }
        }
    }

    // One channel: trim, high/mid/low EQ (all the way left kills it), filter, headphone cue and the fader with its meter.
    component Strip: Item {
        id: strip
        property int i: 0
        property real knob: 32
        readonly property var d: dj.deck(i)
        readonly property string n: dj.name(i)
        Column {
        id: knobs
        width: parent.width
        spacing: 4
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 6
            Knob { size: strip.knob; label: "TRIM"; cid: strip.n + ".trim"; value: ((strip.d.trim || 0) / 12 + 1) / 2; onChanged: function(v) { dj.set(strip.n + ".trim", (v * 2 - 1) * 12) } }
            Knob { size: strip.knob; label: "HI"; cid: strip.n + ".eqHi"; value: ((strip.d.eqHi || 0) + 1) / 2; onChanged: function(v) { dj.set(strip.n + ".eqHi", v * 2 - 1) } }
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 6
            Knob { size: strip.knob; label: "MID"; cid: strip.n + ".eqMid"; value: ((strip.d.eqMid || 0) + 1) / 2; onChanged: function(v) { dj.set(strip.n + ".eqMid", v * 2 - 1) } }
            Knob { size: strip.knob; label: "LOW"; cid: strip.n + ".eqLo"; value: ((strip.d.eqLo || 0) + 1) / 2; onChanged: function(v) { dj.set(strip.n + ".eqLo", v * 2 - 1) } }
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 6
            Knob { size: strip.knob; label: "FILTER"; cid: strip.n + ".filter"; color: dj.deckColor(strip.i); value: ((strip.d.filter || 0) + 1) / 2; onChanged: function(v) { dj.set(strip.n + ".filter", v * 2 - 1) } }
            DeckButton { width: 44; height: 26; anchors.verticalCenter: parent.verticalCenter; label: "CUE"; cid: strip.n + ".pfl"; lit: !!strip.d.pfl; color: "#FFC53D" }
        }
        }
        // The fader takes what's left under the knobs.
        Row {
            anchors { horizontalCenter: parent.horizontalCenter; top: knobs.bottom; topMargin: 6; bottom: parent.bottom }
            spacing: 4
            layoutDirection: strip.i === 0 ? Qt.LeftToRight : Qt.RightToLeft
            Meter { width: 6; height: parent.height; level: strip.d.vu || 0 }
            Fader { width: 34; height: parent.height; value: strip.d.fader === undefined ? 1 : strip.d.fader; cid: strip.n + ".fader"; color: dj.deckColor(strip.i); onChanged: function(v) { dj.set(strip.n + ".fader", v) } }
        }
    }

    component Mixer: Rectangle {
        id: mix
        radius: 12
        color: dj.panel
        // Knobs as big as the strips allow (two to a row), within reason.
        readonly property real knob: Math.max(24, Math.min(32, (width - 20 - 46) / 2 / 2 - 12))
        Row {
            id: strips
            x: 10; y: 10
            width: parent.width - 20
            height: parent.height - 20 - xfadeRow.height - 6 - (phonesRow.visible ? phonesRow.height + 4 : 0)
            Strip { i: 0; knob: mix.knob; width: (parent.width - 46) / 2; height: parent.height }
            Column {
                width: 46
                height: parent.height
                spacing: 6
                Knob { anchors.horizontalCenter: parent.horizontalCenter; size: 28; bipolar: false; label: "MASTER"; cid: "mix.master"; value: dj.st.master || 0; resetTo: 0.85; onChanged: function(v) { dj.set("mix.master", v) } }
                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    height: parent.height - 50
                    spacing: 2
                    Meter { width: 7; height: parent.height; level: dj.st.vuL || 0 }
                    Meter { width: 7; height: parent.height; level: dj.st.vuR || 0 }
                }
            }
            Strip { i: 1; knob: mix.knob; width: (parent.width - 46) / 2; height: parent.height }
        }
        Row {
            id: xfadeRow
            anchors { top: strips.bottom; topMargin: 6; horizontalCenter: parent.horizontalCenter }
            width: parent.width - 20
            height: 32
            spacing: 8
            DeckTag { i: 0; anchors.verticalCenter: parent.verticalCenter }
            Item {
                width: parent.width - 2 * 30 - 16
                height: parent.height
                Fader { anchors.fill: parent; across: true; center: true; cid: "mix.xfader"; color: Theme.text; value: ((dj.st.crossfader || 0) + 1) / 2; resetTo: 0.5; onChanged: function(v) { dj.set("mix.xfader", v * 2 - 1) } }
                KeyHint { cid: "mix.xfader"; anchors { top: parent.top; horizontalCenter: parent.horizontalCenter; topMargin: -4 } }
            }
            DeckTag { i: 1; anchors.verticalCenter: parent.verticalCenter }
        }
        Row {
            id: phonesRow
            visible: !!dj.st.headphones
            anchors { top: xfadeRow.bottom; topMargin: 4; horizontalCenter: parent.horizontalCenter }
            spacing: 14
            Knob { size: 26; bipolar: false; label: "CUE/MST"; cid: "mix.cueMix"; value: dj.st.cueMix || 0; onChanged: function(v) { dj.set("mix.cueMix", v) } }
            Knob { size: 26; bipolar: false; label: "PHONES"; cid: "mix.phones"; value: dj.st.phones || 0; resetTo: 0.85; onChanged: function(v) { dj.set("mix.phones", v) } }
        }
    }

    // ---------------------------------------------------------------- the songs

    // A small text button beside a set's tip.
    component SmallAction: Text {
        signal tapped()
        color: Theme.accent
        font.pixelSize: 12
        font.weight: Font.DemiBold
        leftPadding: 10; rightPadding: 10; topPadding: 5; bottomPadding: 5
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: parent.tapped() }
    }

    component Browser: Rectangle {
        id: br
        radius: 12
        color: dj.panel
        readonly property bool sets: dj.list.tab === "sets"
        readonly property bool typing: search.field.activeFocus
        function showRow(i) { songList.positionViewAtIndex(Math.max(0, i - 2), ListView.Beginning) }
        Row {
            id: brTop
            x: 8; y: 6
            width: parent.width - 16
            height: 36
            spacing: 6
            Repeater {
                model: dj.list.tabs || []
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    height: 28
                    width: tabText.implicitWidth + 24
                    radius: 14
                    color: dj.list.tab === modelData.id ? Theme.accent : "transparent"
                    Text { id: tabText; anchors.centerIn: parent; text: modelData.title; color: dj.list.tab === modelData.id ? "black" : Theme.dim; font.pixelSize: 13; font.weight: Font.DemiBold }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: dj.loadList({ tab: modelData.id }) }
                }
            }
            Item { width: 8; height: 1 }
            SearchField {
                id: search
                visible: !br.sets
                width: Math.max(200, brTop.width - x)
                height: 32
                placeholder: "Search songs"
                onTextChanged: searchTimer.restart()
                Timer { id: searchTimer; interval: 250; onTriggered: dj.loadList({ query: search.text }) }
            }
            Flickable {
                visible: br.sets
                width: Math.max(100, brTop.width - x)
                height: 28
                anchors.verticalCenter: parent.verticalCenter
                contentWidth: styleRow.width
                clip: true
                Row {
                    id: styleRow
                    spacing: 6
                    Repeater {
                        model: dj.list.styles || []
                        Rectangle {
                            height: 26
                            width: styleText.implicitWidth + 22
                            radius: 13
                            color: dj.list.style === modelData.id ? "white" : dj.well
                            Text { id: styleText; anchors.centerIn: parent; text: modelData.text; color: dj.list.style === modelData.id ? "black" : Theme.text; font.pixelSize: 12; font.weight: Font.DemiBold }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: dj.loadList({ style: modelData.id }) }
                        }
                    }
                }
            }
        }
        // Sets: how the style is usually mixed, and what to do with the set.
        Row {
            id: tipRow
            visible: br.sets && (dj.list.tip || "") !== ""
            anchors { top: brTop.bottom; left: parent.left; right: parent.right; leftMargin: 14; rightMargin: 8 }
            height: visible ? 32 : 0
            spacing: 8
            Text { width: parent.width - actions.width - 8; anchors.verticalCenter: parent.verticalCenter; text: dj.list.tip || ""; color: Theme.dim; font.pixelSize: 12; wrapMode: Text.WordWrap; maximumLineCount: 2; elide: Text.ElideRight }
            Row {
                id: actions
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                SmallAction { text: "New set"; onTapped: dj.loadList({ newSet: true }) }
                SmallAction { text: "Use its settings"; onTapped: { core.callNow("dj.deck.sets.apply", {}); dj.poll() } }
                SmallAction { text: "Add to DJ list"; onTapped: core.call("dj.deck.sets.queue", {}, function(ok, r) { if (ok) dj.list = r }) }
            }
        }
        Text {
            visible: !(dj.list.items && dj.list.items.length) && (dj.list.empty || "") !== ""
            anchors { top: tipRow.bottom; left: parent.left; right: parent.right; margins: 16 }
            text: dj.list.empty || ""
            color: Theme.dim
            font.pixelSize: 13
            wrapMode: Text.WordWrap
        }
        ListView {
            id: songList
            anchors { top: tipRow.bottom; left: parent.left; right: parent.right; bottom: parent.bottom; bottomMargin: 6 }
            clip: true
            model: dj.list.items || []
            ScrollBar.vertical: GlassScrollBar {}
            delegate: Rectangle {
                id: row
                width: songList.width
                height: 42
                readonly property var song: modelData.song
                color: index === dj.list.selected ? Qt.rgba(1, 1, 1, 0.1) : "transparent"
                MouseArea {
                    anchors.fill: parent
                    onClicked: { var r = core.callNow("dj.deck.browse", { select: index }); if (r) dj.list = r }
                    onDoubleClicked: { dj.press("browse.load", true); dj.press("browse.load", false) }
                }
                Row {
                    x: 10
                    width: parent.width - 20
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    Text { visible: br.sets; width: 24; anchors.verticalCenter: parent.verticalCenter; horizontalAlignment: Text.AlignRight; text: index + 1; color: "#6E7280"; font.pixelSize: 12 }
                    Cover { width: 34; height: 34; radius: 4; source: Theme.image(row.song) }
                    Column {
                        width: parent.width - (br.sets ? 32 : 0) - 34 - 52 - 44 - 58 - 2 * 40 - 8 * 7
                        anchors.verticalCenter: parent.verticalCenter
                        Text { width: parent.width; text: row.song.name || ""; color: modelData.onDeck >= 0 ? dj.deckColor(modelData.onDeck) : Theme.text; font.pixelSize: 13; elide: Text.ElideRight }
                        Text { width: parent.width; text: Theme.artistOf(row.song); color: Theme.dim; font.pixelSize: 11; elide: Text.ElideRight }
                    }
                    // Energy: how hard it hits (the set builds up from left to right in this bar).
                    Item {
                        width: 44; height: 5
                        anchors.verticalCenter: parent.verticalCenter
                        Rectangle { visible: modelData.energy !== undefined; anchors.fill: parent; radius: 3; color: "#262A33" }
                        Rectangle { visible: modelData.energy !== undefined; height: parent.height; radius: 3; width: parent.width * Math.max(0.05, Math.min(1, modelData.energy || 0)); color: "#FFA43A" }
                    }
                    Text { width: 36; anchors.verticalCenter: parent.verticalCenter; horizontalAlignment: Text.AlignRight; text: modelData.bpm ? modelData.bpm : ""; color: Theme.dim; font.pixelSize: 12; font.family: "monospace" }
                    Text { width: 50; anchors.verticalCenter: parent.verticalCenter; horizontalAlignment: Text.AlignRight; text: Theme.time(row.song.runtimeMs || 0); color: Theme.dim; font.pixelSize: 12; font.family: "monospace" }
                    Repeater {
                        model: 2
                        Rectangle {
                            width: 34; height: 24
                            anchors.verticalCenter: parent.verticalCenter
                            radius: 5
                            color: dj.deckColor(index)
                            Text { anchors.centerIn: parent; text: dj.name(index); color: "black"; font.pixelSize: 12; font.weight: Font.Black }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: dj.load(index, row.song) }
                        }
                    }
                }
            }
        }
    }
}
