import QtQuick

// A capsule chip: the chosen one is a lens of brighter glass and semibold, the others glass cards. Small chips (the
// song lists) are a size down.
Item {
    id: chip
    property string label: ""
    property string icon: ""
    property bool selected: false
    property bool small: false
    signal clicked()
    width: row.width + (small ? 24 : 28)
    height: label.length || icon.length ? labelText.implicitHeight + (small ? 12 : 16) : 0
    GlassCard { anchors.fill: parent; lens: chip.selected; hovered: press.containsMouse }
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 6
        Icon { visible: chip.icon !== ""; name: chip.icon; size: chip.small ? 15 : 17; color: Theme.text; anchors.verticalCenter: parent.verticalCenter }
        Text {
            id: labelText
            text: chip.label
            color: Theme.text
            font.pixelSize: chip.small ? Theme.labelMedium : Theme.labelLarge
            font.weight: chip.selected ? Font.DemiBold : Font.Medium
            anchors.verticalCenter: parent.verticalCenter
        }
    }
    Press { id: press; onClicked: chip.clicked() }
}
