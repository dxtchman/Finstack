import QtQuick

// An on/off setting: its name and a line about it, the glass switch on the right.
Item {
    id: ss
    property string title: ""
    property string detail: ""
    property bool checked: false
    property bool divider: true
    signal toggled(bool on)
    width: parent ? parent.width : 500
    height: Math.max(56, words.height + 20)
    Rectangle { anchors { fill: parent; leftMargin: -8; rightMargin: -8 } radius: 12; color: Qt.rgba(1, 1, 1, press.containsMouse ? 0.05 : 0) }
    Press { id: press; target: null; onClicked: ss.toggled(!ss.checked) }
    Column {
        id: words
        anchors { left: parent.left; right: sw.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
        Text { width: parent.width; text: ss.title; color: Theme.text; font.pixelSize: Theme.bodyLarge; elide: Text.ElideRight }
        Text { visible: ss.detail !== ""; width: parent.width; text: ss.detail; color: Theme.dim; font.pixelSize: Theme.bodySmall; wrapMode: Text.WordWrap }
    }
    GlassSwitch { id: sw; anchors { right: parent.right; verticalCenter: parent.verticalCenter } checked: ss.checked; onToggled: function(on) { ss.toggled(on) } }
    Rectangle { visible: ss.divider; anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: Theme.alpha(Theme.dim, 0.12) }
}
