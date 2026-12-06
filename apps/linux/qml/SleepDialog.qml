import QtQuick

// The sleep timer: after some minutes (fading out over the last 30 seconds), or at the end of the song.
GlassDialog {
    id: dlg
    property color accent: Theme.accent
    property bool fade: true
    readonly property var sleep: win.music ? win.music.sleep : null
    title: "Sleep timer"
    onIsOpenChanged: if (isOpen) fade = !sleep || sleep.fade !== false
    function set(p) {
        p.fade = fade
        core.call("music.sleep", p, function(ok, r) { if (ok) win.music = r; else win.say(r.message); dlg.close() })
    }
    Text {
        visible: !!dlg.sleep
        text: !dlg.sleep ? "" : dlg.sleep.endOfSong ? "Stops at the end of this song" : "Stops in " + Theme.time(dlg.sleep.leftMs)
        color: dlg.accent
        font.pixelSize: Theme.bodyMedium
    }
    Flow {
        width: parent ? parent.width : 380
        spacing: 8
        Repeater { model: [15, 30, 45, 60, 90]; Chip { small: true; label: modelData + " min"; onClicked: dlg.set({ minutes: modelData }) } }
        Chip { small: true; label: "End of song"; selected: !!dlg.sleep && !!dlg.sleep.endOfSong; onClicked: dlg.set({ endOfSong: true }) }
        Chip { visible: !!dlg.sleep; small: true; label: "Turn off"; onClicked: dlg.set({ minutes: 0 }) }
    }
    Item {
        width: parent ? parent.width : 380
        height: 40
        Text { anchors.verticalCenter: parent.verticalCenter; text: "Fade out at the end"; color: Theme.text; font.pixelSize: Theme.bodyLarge }
        GlassSwitch { anchors { right: parent.right; verticalCenter: parent.verticalCenter } checked: dlg.fade; onToggled: function(on) { dlg.fade = on } }
    }
    buttons: [ PillButton { kind: "text"; text: "Close"; onClicked: dlg.close() } ]
}
