import QtQuick

// The song playing, floating above the tab bar (or at the bottom of a page): a round cover, the song and who it's
// by, play or pause and next, and how far in as a thin line along the bottom. Click it for Now playing.
Item {
    id: mini
    readonly property var m: win.music || ({})
    readonly property var song: m.song || null
    property real position: m.positionMs || 0
    onMChanged: position = m.positionMs || 0
    Timer {
        interval: 500; repeat: true; running: mini.visible && !!mini.m.playing
        onTriggered: mini.position = Math.min(mini.position + 500 * (mini.m.speed || 1), mini.m.durationMs || 0)
    }

    FloatingGlass { id: glass; anchors.fill: parent; source: win.glassSource; tint: Theme.surfaceHigh; shadowAlpha: 0.45; shadowSize: 16 }
    Press { id: press; target: mini; hoverScale: 1.0; onClicked: win.open("nowplaying", {}) }
    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: Qt.rgba(1, 1, 1, press.containsMouse ? 0.04 : 0)
        Behavior on color { ColorAnimation { duration: 140 } }
    }

    Cover {
        id: art
        x: 7
        anchors.verticalCenter: parent.verticalCenter
        width: parent.height - 12
        height: width
        round: true
        source: Theme.image(mini.song)
    }
    Column {
        anchors { left: art.right; leftMargin: 12; right: controls.left; rightMargin: 4; verticalCenter: parent.verticalCenter }
        Text {
            width: parent.width
            text: mini.song ? mini.song.name || "" : ""
            color: Theme.text
            font.pixelSize: Theme.bodyMedium
            font.weight: Font.DemiBold
            elide: Text.ElideRight
        }
        Text {
            width: parent.width
            text: Theme.artistOf(mini.song)
            color: Theme.dim
            font.pixelSize: Theme.bodySmall
            elide: Text.ElideRight
        }
    }
    Row {
        id: controls
        anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter }
        IconButton {
            icon: mini.m.playing ? "pause" : "play"
            tip: mini.m.playing ? "Pause" : "Play"
            size: 44
            iconSize: 26
            onClicked: win.toggleMusic()
            Spinner { anchors.centerIn: parent; size: 30; visible: !!mini.m.buffering; color: Theme.alpha(Theme.text, 0.6) }
        }
        IconButton { icon: "next"; tip: "Next"; size: 44; iconSize: 26; enabled: !!mini.m.hasNext; onClicked: win.nextSong() }
    }
    // How far into the song: inset from the round ends.
    Rectangle {
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: 28; rightMargin: 28; bottomMargin: 3 }
        height: 2
        radius: 1
        color: Qt.rgba(1, 1, 1, 0.12)
        Rectangle {
            height: parent.height
            radius: 1
            color: Theme.accent
            width: mini.m.durationMs > 0 ? parent.width * Math.min(1, mini.position / mini.m.durationMs) : 0
        }
    }
}
