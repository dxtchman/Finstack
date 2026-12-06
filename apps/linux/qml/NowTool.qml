import QtQuick

// One of the player's tools along the bottom: an icon over its name, in the song's colour when on.
Item {
    id: t
    property string icon: ""
    property string label: ""
    property bool on: false
    property color color: Theme.accent
    signal clicked()
    width: 66
    height: 56
    opacity: enabled ? 1 : 0.35
    readonly property color tint: on ? color : Qt.rgba(1, 1, 1, 0.82)
    Rectangle { anchors.fill: parent; radius: 14; color: Qt.rgba(1, 1, 1, press.containsMouse && t.enabled ? 0.08 : 0) }
    Column {
        anchors.centerIn: parent
        spacing: 2
        Icon { anchors.horizontalCenter: parent.horizontalCenter; name: t.icon; size: 26; color: t.tint }
        Text { anchors.horizontalCenter: parent.horizontalCenter; text: t.label; color: t.tint; font.pixelSize: Theme.labelMedium; font.weight: Font.Medium }
    }
    Press { id: press; onClicked: t.clicked() }
}
