import QtQuick

// One of the player's tools along the bottom: an icon over its name. On, a lens of bright glass behind it with the
// icon and name full white and bolder, so it can't be missed; off, a quieter white.
Item {
    id: t
    property string icon: ""
    property string label: ""
    property bool on: false
    property color color: Theme.accent
    signal clicked()
    signal held()          // pressed and held (or right-clicked): only when holdable
    property bool holdable: false
    width: 66
    height: 56
    opacity: enabled ? 1 : 0.35
    readonly property color tint: on ? "white" : Qt.rgba(1, 1, 1, 0.62)
    Rectangle { anchors.fill: parent; radius: height / 2; color: Qt.rgba(1, 1, 1, t.on ? (press.containsMouse ? 0.25 : 0.20) : press.containsMouse && t.enabled ? 0.08 : 0) }
    Edge { anchors.fill: parent; radius: height / 2; strength: 1.2; visible: t.on }
    Column {
        anchors.centerIn: parent
        spacing: 2
        Icon { anchors.horizontalCenter: parent.horizontalCenter; name: t.icon; size: 26; color: t.tint }
        Text { anchors.horizontalCenter: parent.horizontalCenter; text: t.label; color: t.tint; font.pixelSize: Theme.labelMedium; font.weight: t.on ? Font.DemiBold : Font.Medium }
    }
    Press {
        id: press
        acceptedButtons: t.holdable ? Qt.LeftButton | Qt.RightButton : Qt.LeftButton
        pressAndHoldInterval: 500
        property bool wasHeld: false
        onPressed: wasHeld = false
        onPressAndHold: if (t.holdable) { wasHeld = true; t.held() }
        onClicked: function(m) {
            if (m && m.button === Qt.RightButton) t.held()
            else if (!wasHeld) t.clicked()
        }
    }
}
