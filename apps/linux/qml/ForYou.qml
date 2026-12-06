import QtQuick
import QtQuick.Controls
import Qt5Compat.GraphicalEffects

// For You: the DJ's card (start a set, or ask it for a playlist from a sentence; the ones made before under it), the
// mixes made from what you play (Made for you, Moods, Decades), Sonic Adventure, and your taste profile.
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
        // The DJ: start a set, or ask it for a playlist, on a card in the theme's DJ colours.
        Item {
            width: parent.width
            height: dj.height + 16
            Item {
                id: dj
                x: 16
                y: 8
                width: parent.width - 32
                height: djCol.height + 36
                // The theme's DJ colours corner to corner, a little see-through so it still reads as glass.
                Rectangle { id: djShape; anchors.fill: parent; radius: Theme.cardRadius; visible: false }
                LinearGradient {
                    anchors.fill: parent
                    source: djShape
                    start: Qt.point(0, 0)
                    end: Qt.point(width, height)
                    opacity: 0.86
                    gradient: Gradient {
                        GradientStop { position: 0; color: Theme.djColors[0] }
                        GradientStop { position: 1; color: Theme.djColors[Theme.djColors.length - 1] }
                    }
                }
                Edge { anchors.fill: parent; radius: Theme.cardRadius; strength: 1 }
                Column {
                    id: djCol
                    x: 18
                    y: 18
                    width: dj.width - 36
                    spacing: 14
                    Item {
                        width: parent.width
                        height: Math.max(44, djText.height)
                        Rectangle {
                            id: djIcon
                            width: 44
                            height: 44
                            radius: 22
                            anchors.verticalCenter: parent.verticalCenter
                            color: Qt.rgba(1, 1, 1, 0.18)
                            Icon { anchors.centerIn: parent; name: "headphones"; size: 22; color: "white" }
                        }
                        Column {
                            id: djText
                            anchors { left: djIcon.right; leftMargin: 14; right: djButton.left; rightMargin: 14; verticalCenter: parent.verticalCenter }
                            Text { text: fy.djOn ? "DJ is on" : "DJ"; color: "white"; font.pixelSize: Theme.titleMedium; font.weight: Font.Bold }
                            Text {
                                width: parent.width
                                text: fy.djOn ? "Playing a set for right now. Stop it whenever you like." : "A set for right now, blended on the beat, with someone talking you through it"
                                color: Qt.rgba(1, 1, 1, 0.82)
                                font.pixelSize: Theme.bodySmall
                                wrapMode: Text.WordWrap
                            }
                        }
                        // Start or stop the set.
                        Item {
                            id: djButton
                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                            width: djButtonText.implicitWidth + 36
                            height: 38
                            GlassCard { anchors.fill: parent; lens: true; hovered: djPress.containsMouse }
                            Text { id: djButtonText; anchors.centerIn: parent; text: fy.djOn ? "Stop" : "Start"; color: "white"; font.pixelSize: Theme.labelLarge; font.weight: Font.DemiBold }
                            Press { id: djPress; onClicked: core.call("music.dj", { accountId: win.musicAccount, on: !fy.djOn }, win.musicDone) }
                        }
                    }
                    Text {
                        width: parent.width
                        text: "Or ask the DJ for a playlist, like \"chill 90s hip hop for studying\" or \"an hour of upbeat rock, no metal\"."
                        color: Qt.rgba(1, 1, 1, 0.82)
                        font.pixelSize: Theme.bodySmall
                        wrapMode: Text.WordWrap
                    }
                    Row {
                        width: parent.width
                        spacing: 8
                        GlassField {
                            id: promptField
                            width: parent.width - makeButton.width - 8
                            placeholderText: "Describe a playlist"
                            placeholderTextColor: Qt.rgba(1, 1, 1, 0.6)
                            onAccepted: fy.make()
                            background: Rectangle {
                                radius: height / 2
                                color: Qt.rgba(1, 1, 1, promptField.activeFocus ? 0.2 : 0.13)
                                border.width: 1
                                border.color: Qt.rgba(1, 1, 1, promptField.activeFocus ? 0.6 : 0.28)
                            }
                        }
                        PillButton { id: makeButton; height: 44; icon: "sparkle"; text: "Make"; busy: fy.making; enabled: promptField.text.trim() !== "" && !fy.making; onClicked: fy.make() }
                    }
                    Text { visible: fy.makeProblem !== ""; width: parent.width; text: fy.makeProblem; color: "#FFD6D6"; font.pixelSize: Theme.bodySmall; wrapMode: Text.WordWrap }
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
        PillButton { x: 8; kind: "text"; pad: 12; icon: "stats"; text: "Your taste profile"; onClicked: win.open("stats", { startAt: "taste" }) }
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
