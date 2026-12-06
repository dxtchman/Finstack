import QtQuick

// A filter that's on or off, as the phone's library filters: a small rounded box, white with a tick when on.
Item {
    id: fc
    property string label: ""
    property bool selected: false
    property bool dropdown: false
    signal clicked()
    width: row.width + (selected ? 16 : 28) + (dropdown ? 4 : 0)
    height: 32
    Rectangle {
        anchors.fill: parent
        radius: 8
        color: fc.selected ? (press.containsMouse ? "#FFFFFF" : Theme.accent) : Qt.rgba(1, 1, 1, press.containsMouse ? 0.08 : 0)
        border.width: fc.selected ? 0 : 1
        border.color: Theme.alpha(Theme.dim, 0.5)
        Behavior on color { ColorAnimation { duration: 120 } }
    }
    Row {
        id: row
        anchors.centerIn: parent
        anchors.horizontalCenterOffset: fc.selected ? 0 : 0
        spacing: 6
        Icon { visible: fc.selected; name: "check"; size: 18; color: Theme.accentInk; anchors.verticalCenter: parent.verticalCenter }
        Text {
            text: fc.label
            color: fc.selected ? Theme.accentInk : Theme.text
            font.pixelSize: Theme.labelLarge
            font.weight: Font.Medium
            anchors.verticalCenter: parent.verticalCenter
        }
        Icon { visible: fc.dropdown; name: "down"; size: 18; color: fc.selected ? Theme.accentInk : Theme.dim; anchors.verticalCenter: parent.verticalCenter }
    }
    Press { id: press; pressScale: 0.95; onClicked: fc.clicked() }
}
