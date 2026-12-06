import QtQuick

// Speed and pitch set apart (pitch in semitones), and skipping silence. Changes are heard straight away.
GlassDialog {
    id: dlg
    property color accent: Theme.accent
    property real speed: 1
    property real semitones: 0
    title: "Speed and pitch"
    onIsOpenChanged: if (isOpen) {
        speed = win.musicSettings.speed || 1
        semitones = Math.round(12 * Math.log(win.musicSettings.pitch || 1) / Math.log(2))
    }
    Text { text: "Speed  " + dlg.speed.toFixed(2) + "×"; color: Theme.text; font.pixelSize: Theme.bodyLarge }
    GlassSlider {
        width: parent ? parent.width : 380
        from: 0.5
        to: 2
        stepSize: 0.05
        value: dlg.speed
        accent: dlg.accent
        onMoved: function(v) { dlg.speed = v }
        onReleased: function(v) { dlg.speed = v; win.setMusicSetting("speed", v) }
    }
    Row {
        spacing: 6
        Repeater {
            model: [0.75, 1, 1.25, 1.5, 2]
            Chip { small: true; label: modelData === 1 ? "1×" : modelData + "×"; selected: Math.abs(dlg.speed - modelData) < 0.01; onClicked: { dlg.speed = modelData; win.setMusicSetting("speed", modelData) } }
        }
    }
    Text {
        topPadding: 8
        text: dlg.semitones === 0 ? "Pitch  as recorded" : "Pitch  " + (dlg.semitones > 0 ? "+" : "") + dlg.semitones + " semitones"
        color: Theme.text
        font.pixelSize: Theme.bodyLarge
    }
    GlassSlider {
        width: parent ? parent.width : 380
        from: -6
        to: 6
        stepSize: 1
        value: dlg.semitones
        accent: dlg.accent
        onMoved: function(v) { dlg.semitones = Math.round(v) }
        onReleased: function(v) { dlg.semitones = Math.round(v); win.setMusicSetting("pitch", Math.pow(2, dlg.semitones / 12)) }
    }
    Item {
        width: parent ? parent.width : 380
        height: 48
        Column {
            anchors.verticalCenter: parent.verticalCenter
            Text { text: "Skip silence"; color: Theme.text; font.pixelSize: Theme.bodyLarge }
            Text { text: "Leaves out long quiet stretches"; color: Theme.dim; font.pixelSize: Theme.bodySmall }
        }
        GlassSwitch { anchors { right: parent.right; verticalCenter: parent.verticalCenter } checked: !!win.musicSettings.skipSilence; onToggled: function(on) { win.setMusicSetting("skipSilence", on) } }
    }
    buttons: [
        PillButton { text: "Done"; onClicked: dlg.close() },
        PillButton { kind: "text"; text: "Reset"; onClicked: { dlg.speed = 1; dlg.semitones = 0; win.setMusicSetting("speed", 1); win.setMusicSetting("pitch", 1) } }
    ]
}
