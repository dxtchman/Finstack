import QtQuick

// What makes a control clickable: the hand cursor, hover, and the press the phone's glass has (it gives to 93 % and
// springs back, a little bouncy). Put it inside the control; it scales the control (or target).
MouseArea {
    id: press
    property Item target: parent
    property real pressScale: 0.93
    property real hoverScale: 1
    property real s: pressed ? pressScale : (containsMouse ? hoverScale : 1)
    anchors.fill: parent
    hoverEnabled: true
    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
    Behavior on s { SpringAnimation { spring: 6; damping: 0.32; epsilon: 0.001 } }
    Binding { target: press.target; property: "scale"; value: press.s; when: !!press.target }
}
