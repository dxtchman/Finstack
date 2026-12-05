import QtQuick
import QtQuick.Controls

// The player bar: the song (click to open the player), the controls with the seek bar in the middle, the radio
// mode, the DJ and volume on the right.
Glass {
    id: bar
    high: true
    signal open()
    property var m: win.music || ({})
    property var song: m.song || null
    property real pos: m.positionMs || 0
    property bool seeking: false
    Timer {
        interval: 500; repeat: true; running: !!bar.m.playing && !bar.seeking
        onTriggered: bar.pos = Math.min(bar.pos + 500 * (bar.m.speed || 1), bar.m.durationMs || 0)
    }
    onMChanged: if (!seeking) pos = m.positionMs || 0

    // The song.
    Row {
        anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter }
        spacing: 12
        width: parent.width * 0.28
        Rectangle {
            width: 58; height: 58; radius: 10; color: Theme.panel; clip: true
            Image { anchors.fill: parent; source: Theme.image(bar.song); fillMode: Image.PreserveAspectCrop; asynchronous: true; sourceSize.width: 120 }
        }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 72
            Text { text: bar.song ? bar.song.name : ""; color: Theme.text; font.pixelSize: 15; font.weight: Font.DemiBold; elide: Text.ElideRight; width: parent.width }
            Text { text: Theme.artistOf(bar.song); color: Theme.dim; font.pixelSize: 13; elide: Text.ElideRight; width: parent.width }
        }
        MouseArea { width: parent.width; height: 58; cursorShape: Qt.PointingHandCursor; onClicked: bar.open() }
    }
    // The controls and the seek bar.
    Column {
        anchors.centerIn: parent
        width: parent.width * 0.4
        spacing: 2
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 10
            IconButton { glyph: "⤮"; active: !!bar.m.shuffle; onClicked: core.call("music.setShuffle", { on: !bar.m.shuffle }, function(ok, r) { if (ok) win.music = r }) }
            IconButton { glyph: "⏮"; onClicked: core.call("music.previous", {}, function(ok, r) { if (ok) win.music = r }) }
            Rectangle {
                width: 42; height: 42; radius: 21; color: "white"
                Text { anchors.centerIn: parent; text: bar.m.playing ? "❚❚" : "▶"; color: "black"; font.pixelSize: bar.m.playing ? 14 : 18 }
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: core.call("music.toggle", {}, function(ok, r) { if (ok) win.music = r }) }
            }
            IconButton { glyph: "⏭"; onClicked: core.call("music.next", {}, function(ok, r) { if (ok) win.music = r }) }
            IconButton {
                glyph: bar.m.repeat === "one" ? "🔂" : "🔁"; active: !!bar.m.repeat && bar.m.repeat !== "off"
                onClicked: core.call("music.setRepeat", { mode: bar.m.repeat === "off" ? "all" : bar.m.repeat === "all" ? "one" : "off" }, function(ok, r) { if (ok) win.music = r })
            }
        }
        Row {
            width: parent.width; spacing: 8
            Text { text: Theme.time(bar.pos); color: Theme.dim; font.pixelSize: 11; width: 40; horizontalAlignment: Text.AlignRight; anchors.verticalCenter: parent.verticalCenter }
            Slider {
                width: parent.width - 96; from: 0; to: Math.max(1, bar.m.durationMs || 1); value: bar.pos
                onPressedChanged: { bar.seeking = pressed; if (!pressed) core.call("music.seek", { positionMs: Math.round(value) }, function(ok, r) { if (ok) win.music = r }) }
                onMoved: bar.pos = value
            }
            Text { text: "-" + Theme.time((bar.m.durationMs || 0) - bar.pos); color: Theme.dim; font.pixelSize: 11; width: 44; anchors.verticalCenter: parent.verticalCenter }
        }
    }
    // Volume.
    Row {
        anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
        spacing: 8
        Text { text: "🔊"; color: Theme.dim; font.pixelSize: 15; anchors.verticalCenter: parent.verticalCenter }
        Slider {
            width: 120; from: 0; to: 1; value: bar.m.volume !== undefined ? bar.m.volume : 1
            onMoved: core.call("music.settings.set", { volume: value }, function() {})
        }
    }
}
