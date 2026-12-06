import QtQuick

// The song playing, floating above the tab bar (or at the bottom of a page): a round cover, the song and who it's
// by, play or pause and next, and how far in as a thin line along the bottom. Click it for Now playing.
// While another device plays and this computer doesn't: that device's song, "Playing on <device>", and its controls
// (when it takes them); click it for the devices.
Item {
    id: mini
    readonly property var remote: win.elsewhere || null
    readonly property var m: win.music || ({})
    readonly property var song: remote ? remote.item : (m.song || null)
    readonly property bool playing: remote ? !!remote.playing : !!m.playing
    readonly property real duration: remote ? (remote.durationMs || 0) : (m.durationMs || 0)
    property real position: m.positionMs || 0
    onMChanged: if (!remote) position = m.positionMs || 0
    onRemoteChanged: position = remote ? win.devicePosition(remote) : (m.positionMs || 0)
    Timer {
        interval: 500; repeat: true; running: mini.visible && mini.playing
        onTriggered: mini.position = mini.remote ? win.devicePosition(mini.remote)
                                                 : Math.min(mini.position + 500 * (mini.m.speed || 1), mini.m.durationMs || 0)
    }

    FloatingGlass { id: glass; anchors.fill: parent; source: win.glassSource; tint: Theme.surfaceHigh; shadowAlpha: 0.45; shadowSize: 16 }
    Press { id: press; target: mini; hoverScale: 1.0; onClicked: mini.remote ? win.openDevices() : win.open("nowplaying", {}) }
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
        Row {
            width: parent.width
            spacing: 4
            Icon { visible: !!mini.remote; name: "volume"; size: 14; color: Theme.connect; anchors.verticalCenter: parent.verticalCenter }
            Text {
                width: parent.width - (mini.remote ? 18 : 0)
                text: mini.remote ? "Playing on " + (mini.remote.name || "another device") : Theme.artistOf(mini.song)
                color: mini.remote ? Theme.connect : Theme.dim
                font.pixelSize: Theme.bodySmall
                elide: Text.ElideRight
            }
        }
    }
    Row {
        id: controls
        anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter }
        IconButton {
            visible: !mini.remote || !!mini.remote.canControl
            icon: mini.playing ? "pause" : "play"
            tip: mini.playing ? "Pause" : "Play"
            size: 44
            iconSize: 26
            onClicked: mini.remote ? win.controlDevice(mini.remote, mini.playing ? "pause" : "resume") : win.toggleMusic()
            Spinner { anchors.centerIn: parent; size: 30; visible: !mini.remote && !!mini.m.buffering; color: Theme.alpha(Theme.text, 0.6) }
        }
        IconButton {
            visible: !mini.remote || !!mini.remote.canControl
            icon: "next"; tip: "Next"; size: 44; iconSize: 26
            enabled: mini.remote ? true : !!mini.m.hasNext
            onClicked: mini.remote ? win.controlDevice(mini.remote, "next") : win.nextSong()
        }
        // An app that takes no commands (Sonicwave): what it plays can still be brought here.
        IconButton {
            visible: !!mini.remote && !mini.remote.canControl
            icon: "computer"; tip: "Play here"; size: 44; iconSize: 24
            onClicked: devicesSheet.playHere(mini.remote)
        }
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
            color: mini.remote ? Theme.connect : Theme.accent
            width: mini.duration > 0 ? parent.width * Math.min(1, mini.position / mini.duration) : 0
        }
    }
}
