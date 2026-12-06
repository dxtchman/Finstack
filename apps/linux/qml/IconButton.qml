import QtQuick

// A plain round icon button (no glass): a soft circle under the mouse; it gives when pressed.
Item {
    id: b
    property string icon: ""
    property real size: 40
    property real iconSize: 24
    property color color: Theme.text
    property string tip: ""
    signal clicked()
    width: size
    height: size
    opacity: enabled ? 1 : 0.35
    Rectangle {
        anchors.fill: parent
        radius: width / 2
        color: Qt.rgba(1, 1, 1, press.containsMouse && b.enabled ? (press.pressed ? 0.16 : 0.09) : 0)
        Behavior on color { ColorAnimation { duration: 120 } }
    }
    Icon { anchors.centerIn: parent; name: b.icon; size: b.iconSize; color: b.color }
    Press { id: press; onContainsMouseChanged: if (hint.item) hint.item.hover(containsMouse); onPressedChanged: if (pressed && hint.item) hint.item.hover(false); onClicked: b.clicked() }
    // Its name under it after a moment (made only for buttons that have one).
    Loader { id: hint; active: b.tip !== ""; sourceComponent: Tip { target: b; text: b.tip } }
}
