import QtQuick
import QtQuick.Controls

// The full player: the cover large over its own colours, the song, the controls, and the radio modes (hold the
// repeat button on the phone; here they're right under the controls).
Rectangle {
    id: np
    signal close()
    color: Theme.base
    property var m: win.music || ({})
    property var song: m.song || null
    property string radioMode: "off"
    function loadRadio() { core.call("music.radioModes", {}, function(ok, r) { if (ok) { modes.model = r.modes; radioMode = r.mode } }) }
    onVisibleChanged: if (visible) loadRadio()

    Image {
        anchors.fill: parent; source: Theme.image(np.song); fillMode: Image.PreserveAspectCrop; opacity: 0.25; asynchronous: true
        sourceSize.width: 64   // small and stretched: a soft blur of the cover's colours
        smooth: true
    }
    Rectangle { anchors.fill: parent; gradient: Gradient { GradientStop { position: 0; color: Qt.rgba(0, 0, 0, 0.35) } GradientStop { position: 1; color: Qt.rgba(0, 0, 0, 0.85) } } }
    IconButton { anchors { left: parent.left; top: parent.top; margins: 18 }
        glyph: "⌄"; size: 44; onClicked: np.close() }

    Row {
        anchors.centerIn: parent
        spacing: 56
        Rectangle {
            width: Math.min(np.height * 0.6, 520); height: width; radius: 24; color: Theme.panel; clip: true
            Image { anchors.fill: parent; source: Theme.image(np.song); fillMode: Image.PreserveAspectCrop; asynchronous: true }
        }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 14
            width: 420
            Text { text: np.song ? np.song.name : ""; color: Theme.text; font.pixelSize: 36; font.weight: Font.Bold; width: parent.width; wrapMode: Text.WordWrap }
            Text { text: Theme.artistOf(np.song); color: Theme.dim; font.pixelSize: 18; width: parent.width; wrapMode: Text.WordWrap }
            Text { text: np.song && np.song.album ? np.song.album : ""; color: Theme.dim; font.pixelSize: 15; width: parent.width; elide: Text.ElideRight }
            Item { width: 1; height: 10 }
            Row {
                spacing: 18
                IconButton { glyph: "⏮"; size: 48; onClicked: core.call("music.previous", {}, function(ok, r) { if (ok) win.music = r }) }
                Rectangle {
                    width: 72; height: 72; radius: 36; color: "white"
                    Text { anchors.centerIn: parent; text: np.m.playing ? "❚❚" : "▶"; color: "black"; font.pixelSize: 26 }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: core.call("music.toggle", {}, function(ok, r) { if (ok) win.music = r }) }
                }
                IconButton { glyph: "⏭"; size: 48; onClicked: core.call("music.next", {}, function(ok, r) { if (ok) win.music = r }) }
            }
            Text { text: "When the queue runs out"; color: Theme.dim; font.pixelSize: 12; topPadding: 12 }
            Flow {
                width: parent.width; spacing: 8
                Chip { label: "Off"; selected: np.radioMode === "off"; onClicked: { core.callNow("music.settings.set", { radioMode: "off" }); np.radioMode = "off" } }
                Repeater {
                    id: modes
                    Chip { label: modelData.title; selected: np.radioMode === modelData.id; onClicked: { core.callNow("music.settings.set", { radioMode: modelData.id }); np.radioMode = modelData.id } }
                }
            }
            Row {
                spacing: 10; topPadding: 8
                Button { text: "Sonic radio from this song"; enabled: !!np.song; onClicked: core.call("music.sonicRadio", { accountId: win.musicAccount, id: np.song.id }, function(ok, r) { if (ok) win.playIds(r.songs.map(function(s) { return s.id }), "", false); else win.say(r.message) }) }
            }
        }
    }
}
