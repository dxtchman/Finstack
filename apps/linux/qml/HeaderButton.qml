import QtQuick

// A round glass button in a header (Settings, Refresh, Back): 42 px, the icon 21 px; it gives when pressed.
Item {
    id: b
    property string icon: ""
    property real size: 42
    property real iconSize: 21
    property color iconColor: Theme.text
    property string tip: ""
    property bool onArt: false        // over a picture: darker glass, so it stands out
    signal clicked()
    width: size
    height: size
    Rectangle { anchors.fill: parent; radius: width / 2; visible: b.onArt; color: Qt.rgba(0, 0, 0, press.containsMouse ? 0.5 : 0.38) }
    GlassCard { anchors.fill: parent; hovered: press.containsMouse }
    Icon { anchors.centerIn: parent; name: b.icon; size: b.iconSize; color: b.iconColor }
    Press { id: press; onContainsMouseChanged: if (hint.item) hint.item.hover(containsMouse); onPressedChanged: if (pressed && hint.item) hint.item.hover(false); onClicked: b.clicked() }
    // Its name under it after a moment (made only for buttons that have one).
    Loader { id: hint; active: b.tip !== ""; sourceComponent: Tip { target: b; text: b.tip } }
}
