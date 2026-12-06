import QtQuick
import QtQuick.Controls

// For You: the DJ, making a playlist from a sentence (and the ones made before), the mixes made from what you play
// (Made for you, Moods, Decades), Sonic Adventure, and what Finstack has learned of your taste.
Flickable {
    id: fy
    contentHeight: col.height + win.bottomRoom
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: GlassScrollBar {}
    property real lastY: 0
    onContentYChanged: { win.scrolledBy(contentY - lastY, contentY); lastY = contentY }
    property var mixes: null
    property string error: ""
    property var prompts: []
    readonly property var made: (mixes || []).filter(function(m) { return m.kind !== "mood" && m.kind !== "decade" })
    readonly property var moods: (mixes || []).filter(function(m) { return m.kind === "mood" })
    readonly property var decades: (mixes || []).filter(function(m) { return m.kind === "decade" })
    readonly property bool djOn: !!(win.music && win.music.dj)
    readonly property string key: win.musicAccount + "|" + win.musicVersion
    onKeyChanged: load()
    Component.onCompleted: load()
    function load() {
        core.call("music.forYou", { accountId: win.musicAccount }, function(ok, r) {
            if (ok) { mixes = r.mixes || []; error = "" } else { error = r.message; if (mixes === null) mixes = [] }
        })
        loadPrompts()
    }
    function loadPrompts() {
        core.call("music.prompts", { accountId: win.musicAccount }, function(ok, r) { if (ok) fy.prompts = r.prompts || [] })
    }
    readonly property var gradients: [["#ff7b4397", "#ffdc2430"], ["#ff1d976c", "#ff93f9b9"], ["#ff4568dc", "#ffb06ab3"],
        ["#ffff512f", "#ffdd2476"], ["#ff0f2027", "#ff2c5364"], ["#ffee9ca7", "#ffffdde1"]]
    // A playlist made from a sentence, as a mix card in one of six gradients picked by its words.
    function promptMix(p) {
        var h = 0, t = String(p.text || "")
        for (var i = 0; i < t.length; i++) h = (h * 31 + t.charCodeAt(i)) | 0
        var g = gradients[Math.abs(h) % gradients.length]
        return { id: p.id, title: p.title, subtitle: p.summary, c1: g[0], c2: g[1], count: p.count }
    }
    function openMix(m, fetch) {
        win.open("songs", { fetch: fetch || "music.mix", fetchId: m.id, title: m.title || "", subtitle: m.subtitle || "", covers: m.covers || [], c1: m.c1 || "", c2: m.c2 || "" })
    }
    property bool making: false
    property string makeProblem: ""
    function make() {
        var t = promptField.text.trim()
        if (t === "" || making) return
        making = true
        makeProblem = ""
        core.call("music.prompt", { accountId: win.musicAccount, text: t }, function(ok, r) {
            making = false
            if (!ok) { makeProblem = r.message; return }
            if (!r.songs || !r.songs.length) { makeProblem = "Nothing in your library fits that yet. Try other words."; return }
            promptField.text = ""
            var m = promptMix({ id: r.id, title: r.title, summary: r.summary, text: t })
            win.open("songs", { fetch: "music.prompt.songs", fetchId: r.id, title: r.title || "", subtitle: r.summary || "", c1: m.c1, c2: m.c2, songs: r.songs })
            loadPrompts()
        })
    }

    Column {
        id: col
        width: fy.width
        spacing: 0
        // The DJ.
        Item {
            width: parent.width
            height: dj.height + 16
            GlassCard {
                id: dj
                x: 16
                y: 8
                width: parent.width - 32
                height: djCol.height + 32
                radius: Theme.cardRadius
                hovered: djPress.containsMouse
                Row {
                    x: 16
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 14
                    Rectangle {
                        width: 44
                        height: 44
                        radius: 22
                        color: fy.djOn ? Theme.accent : Qt.rgba(1, 1, 1, 0.1)
                        anchors.verticalCenter: parent.verticalCenter
                        Icon { anchors.centerIn: parent; name: "sonic"; size: 24; color: fy.djOn ? Theme.accentInk : Theme.text }
                    }
                    Column {
                        id: djCol
                        width: dj.width - 100
                        anchors.verticalCenter: parent.verticalCenter
                        Text { text: fy.djOn ? "DJ is on" : "DJ"; color: Theme.text; font.pixelSize: Theme.titleMedium; font.weight: Font.DemiBold }
                        Text {
                            width: parent.width
                            text: fy.djOn ? "Click to stop the DJ" : "A set for right now, blended on the beat, with someone talking you through it"
                            color: Theme.dim
                            font.pixelSize: Theme.bodySmall
                            wrapMode: Text.WordWrap
                        }
                    }
                }
                Press { id: djPress; hoverScale: 1; pressScale: 0.98; onClicked: core.call("music.dj", { accountId: win.musicAccount, on: !fy.djOn }, win.musicDone) }
            }
        }
        // Make a playlist from a sentence.
        Item {
            width: parent.width
            height: prompt.height + 16
            GlassCard {
                id: prompt
                x: 16
                y: 8
                width: parent.width - 32
                height: promptCol.height + 32
                radius: Theme.cardRadius
                Column {
                    id: promptCol
                    x: 16
                    y: 16
                    width: parent.width - 32
                    spacing: 4
                    Row {
                        spacing: 8
                        Icon { name: "sparkle"; size: 20; color: Theme.accent; anchors.verticalCenter: parent.verticalCenter }
                        Text { text: "Make a playlist"; color: Theme.text; font.pixelSize: Theme.titleMedium; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
                    }
                    Text {
                        width: parent.width
                        bottomPadding: 8
                        text: "Say what you want to hear, like \"chill 90s hip hop for studying\" or \"an hour of upbeat rock, no metal\"."
                        color: Theme.dim
                        font.pixelSize: Theme.bodySmall
                        wrapMode: Text.WordWrap
                    }
                    Row {
                        width: parent.width
                        spacing: 8
                        GlassField { id: promptField; width: parent.width - makeButton.width - 8; placeholderText: "Describe a playlist"; onAccepted: fy.make() }
                        PillButton { id: makeButton; height: 44; text: "Make"; busy: fy.making; enabled: promptField.text.trim() !== "" && !fy.making; onClicked: fy.make() }
                    }
                    Text { visible: fy.makeProblem !== ""; topPadding: 6; width: parent.width; text: fy.makeProblem; color: Theme.error; font.pixelSize: Theme.bodySmall; wrapMode: Text.WordWrap }
                }
            }
        }
        MixRow { title: "Made by the DJ"; mixes: fy.prompts.map(function(p) { return fy.promptMix(p) }); onPicked: function(m) { fy.openMix(m, "music.prompt.songs") } }
        MixRow { title: "Made for you"; mixes: fy.made; onPicked: function(m) { fy.openMix(m) } }
        MixRow { title: "Moods"; mixes: fy.moods; onPicked: function(m) { fy.openMix(m) } }
        MixRow { title: "Decades"; mixes: fy.decades; onPicked: function(m) { fy.openMix(m) } }
        Item { width: 1; height: 8 }
        // Sonic Adventure.
        Item {
            width: parent.width
            height: adv.height + 16
            GlassCard {
                id: adv
                x: 16
                y: 8
                width: parent.width - 32
                height: 76
                radius: Theme.cardRadius
                hovered: advPress.containsMouse
                Row {
                    x: 16
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 14
                    Icon { name: "explore"; size: 26; color: Theme.accent; anchors.verticalCenter: parent.verticalCenter }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        Text { text: "Sonic Adventure"; color: Theme.text; font.pixelSize: Theme.titleMedium; font.weight: Font.DemiBold }
                        Text { text: "Pick two songs. The music travels from one to the other, a little at a time."; color: Theme.dim; font.pixelSize: Theme.bodySmall; width: adv.width - 80; elide: Text.ElideRight }
                    }
                }
                Press { id: advPress; hoverScale: 1; pressScale: 0.98; onClicked: win.open("taste", { mode: "adventure" }) }
            }
        }
        PillButton { x: 8; kind: "text"; pad: 12; text: "What Finstack has learned of your taste"; onClicked: win.open("taste", {}) }
        Item { width: 1; height: 8 }
        Item {
            width: parent.width
            height: 90
            visible: fy.mixes === null
            Spinner { anchors.centerIn: parent; size: 28 }
        }
        Text {
            visible: fy.error !== ""
            leftPadding: 20
            text: fy.error
            color: Theme.error
            font.pixelSize: Theme.bodyMedium
        }
        Text {
            visible: fy.mixes !== null && fy.mixes.length === 0 && fy.error === ""
            padding: 20
            text: "Mixes appear here as the library copies and you listen."
            color: Theme.dim
            font.pixelSize: Theme.bodyMedium
        }
    }
}
