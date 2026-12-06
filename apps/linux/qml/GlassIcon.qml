import QtQuick

// A round control on the player: clear glass over the cover's colours, the icon in white; it gives when pressed.
Item {
    id: g
    property string icon: ""
    property real size: 46
    property real iconSize: 24
    property color iconColor: "white"
    property string tip: ""
    signal clicked()
    width: size
    height: size
    Rectangle {
        anchors.fill: parent
        radius: width / 2
        color: Qt.rgba(1, 1, 1, press.containsMouse ? 0.13 : 0.07)
        Behavior on color { ColorAnimation { duration: 120 } }
    }
    Edge { anchors.fill: parent; radius: width / 2; strength: 1 }
    Icon { anchors.centerIn: parent; name: g.icon; size: g.iconSize; color: g.iconColor }
    Press { id: press; onContainsMouseChanged: if (hint.item) hint.item.hover(containsMouse); onPressedChanged: if (pressed && hint.item) hint.item.hover(false); onClicked: g.clicked() }
    // Its name under it after a moment (made only for buttons that have one).
    Loader { id: hint; active: g.tip !== ""; sourceComponent: Tip { target: g; text: g.tip } }
}
