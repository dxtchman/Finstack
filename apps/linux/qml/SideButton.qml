import QtQuick

// Sing and the DJ, either side of the record: a round of glass with the icon, its name under it.
Item {
    id: b
    property string icon: ""
    property string label: ""
    property bool on: false
    property color color: Theme.accent
    signal clicked()
    width: 72
    height: 78
    Column {
        anchors.centerIn: parent
        spacing: 4
        Item {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 50
            height: 50
            Rectangle { anchors.fill: parent; radius: 25; color: Qt.rgba(1, 1, 1, press.containsMouse ? 0.14 : 0.08) }
            Edge { anchors.fill: parent; radius: 25 }
            Icon { anchors.centerIn: parent; name: b.icon; size: 26; color: b.on ? b.color : "white" }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: b.label
            color: b.on ? b.color : Qt.rgba(1, 1, 1, 0.75)
            font.pixelSize: Theme.labelMedium
            font.weight: Font.Medium
        }
    }
    Press { id: press; onClicked: b.clicked() }
}
