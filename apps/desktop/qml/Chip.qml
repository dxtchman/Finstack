import QtQuick

Rectangle {
    id: c
    property string label: ""
    property bool selected: false
    signal clicked()
    height: 32
    width: t.implicitWidth + 28
    radius: 16
    color: selected ? Theme.accent : (area.containsMouse ? Theme.panelHigh : Theme.panel)
    border.color: selected ? "transparent" : Theme.rim
    Text { id: t; anchors.centerIn: parent; text: c.label; color: Theme.text; font.pixelSize: 13; font.weight: Font.DemiBold }
    MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: c.clicked() }
}
