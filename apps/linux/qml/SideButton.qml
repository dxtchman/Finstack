import QtQuick

// Sing and the DJ, either side of the record: a round of glass with the icon, its name under it.
Item {
    id: b
    property string icon: ""
    property string label: ""
    property bool on: false
    property color color: Theme.accent
    signal clicked()
    signal held()          // pressed and held (or right-clicked): only when holdable
    property bool holdable: false
    property bool dimmed: false   // not available: greyed out (it still answers a tap)
    opacity: dimmed ? 0.38 : 1
    width: 72
    height: 78
    Column {
        anchors.centerIn: parent
        spacing: 4
        Item {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 50
            height: 50
            // On: bright glass with a strong edge, the icon full white.
            Rectangle { anchors.fill: parent; radius: 25; color: Qt.rgba(1, 1, 1, b.on ? (press.containsMouse ? 0.30 : 0.24) : press.containsMouse ? 0.14 : 0.08) }
            Edge { anchors.fill: parent; radius: 25; strength: b.on ? 1.5 : 1 }
            Icon { anchors.centerIn: parent; name: b.icon; size: 26; color: b.on ? "white" : Qt.rgba(1, 1, 1, 0.82) }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: b.label
            color: b.on ? "white" : Qt.rgba(1, 1, 1, 0.62)
            font.pixelSize: Theme.labelMedium
            font.weight: b.on ? Font.DemiBold : Font.Medium
        }
    }
    Press {
        id: press
        acceptedButtons: b.holdable ? Qt.LeftButton | Qt.RightButton : Qt.LeftButton
        pressAndHoldInterval: 500
        property bool wasHeld: false
        onPressed: wasHeld = false
        onPressAndHold: if (b.holdable) { wasHeld = true; b.held() }
        onClicked: function(m) {
            if (m && m.button === Qt.RightButton) b.held()
            else if (!wasHeld) b.clicked()
        }
    }
}
