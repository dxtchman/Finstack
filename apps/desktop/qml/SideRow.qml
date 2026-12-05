import QtQuick

Rectangle {
    id: r
    property string glyph: ""
    property string label: ""
    property bool selected: false
    signal clicked()
    width: parent ? parent.width : 200
    height: 38
    radius: 12
    color: selected ? Theme.panelHigh : (area.containsMouse ? Theme.panel : "transparent")
    Row {
        anchors.verticalCenter: parent.verticalCenter
        x: 12; spacing: 12
        Text { text: r.glyph; color: r.selected ? Theme.accent : Theme.dim; font.pixelSize: 16; width: 20; horizontalAlignment: Text.AlignHCenter }
        Text { text: r.label; color: r.selected ? Theme.text : Theme.dim; font.pixelSize: 14; font.weight: r.selected ? Font.DemiBold : Font.Normal }
    }
    MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: r.clicked() }
}
