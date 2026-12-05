import QtQuick

// A round text-glyph button: dim, or the accent when on; a soft circle under the mouse.
Item {
    id: b
    property string glyph: ""
    property bool active: false
    property int size: 36
    property real glyphSize: size * 0.5
    property string tip: ""
    signal clicked()
    width: size; height: size
    Rectangle { anchors.fill: parent; radius: width / 2; color: Theme.panelHigh; visible: area.containsMouse }
    Text { anchors.centerIn: parent; text: b.glyph; color: b.active ? Theme.accent : Theme.text; font.pixelSize: b.glyphSize }
    MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: b.clicked() }
}
