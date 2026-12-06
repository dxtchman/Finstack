import QtQuick
import Qt5Compat.GraphicalEffects

// The glass slider: a thin glass track with a bright fill and a round glass knob that catches the light and grows a
// little while held. It shows the dragged value while held and reports it when let go.
Item {
    id: s
    property real from: 0
    property real to: 1
    property real value: 0
    property real stepSize: 0
    property color accent: Theme.accent
    property bool wheelChanges: false  // the wheel moves it (volume); elsewhere the wheel scrolls the page
    readonly property bool held: area.pressed
    property real dragged: value
    readonly property real shown: held ? dragged : value
    readonly property real frac: to > from ? Math.max(0, Math.min(1, (shown - from) / (to - from))) : 0
    signal moved(real v)
    signal released(real v)
    implicitHeight: 30
    implicitWidth: 200

    function valueAt(x) {
        var f = Math.max(0, Math.min(1, (x - 13) / Math.max(1, width - 26)))
        var v = from + f * (to - from)
        if (stepSize > 0) v = from + Math.round((v - from) / stepSize) * stepSize
        return v
    }
    Rectangle {
        id: track
        anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter }
        height: 7
        radius: 3.5
        color: Qt.rgba(1, 1, 1, 0.10)
        Edge { anchors.fill: parent; radius: 3.5; strength: 0.7 }
        Rectangle {
            height: parent.height
            radius: 3.5
            width: Math.max(height, 13 + s.frac * (s.width - 26))
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Theme.alpha(s.accent, 0.55) }
                GradientStop { position: 1; color: Theme.alpha(s.accent, 0.95) }
            }
        }
    }
    Item {
        id: knob
        width: 26
        height: 26
        x: s.frac * (s.width - 26)
        anchors.verticalCenter: parent.verticalCenter
        scale: s.held ? 1.18 : (area.containsMouse ? 1.06 : 1)
        Behavior on scale { SpringAnimation { spring: 6; damping: 0.35; epsilon: 0.002 } }
        RectangularGlow { anchors.fill: parent; glowRadius: 6; spread: 0; color: Qt.rgba(0, 0, 0, 0.45); cornerRadius: 13 + glowRadius }
        Rectangle {
            anchors.fill: parent
            radius: 13
            gradient: Gradient {
                GradientStop { position: 0; color: "#FFFFFF" }
                GradientStop { position: 1; color: "#E6E8EE" }
            }
        }
        Edge { anchors.fill: parent; radius: 13; strength: 1.4 }
    }
    MouseArea {
        id: area
        anchors.fill: parent
        anchors.topMargin: -6
        anchors.bottomMargin: -6
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        preventStealing: true
        onPressed: function(m) { s.dragged = s.valueAt(m.x); s.moved(s.dragged) }
        onPositionChanged: function(m) { if (pressed) { s.dragged = s.valueAt(m.x); s.moved(s.dragged) } }
        onReleased: s.released(s.dragged)
        onWheel: function(w) {
            if (!s.wheelChanges) { w.accepted = false; return }
            var step = s.stepSize > 0 ? s.stepSize : (s.to - s.from) / 50
            var v = Math.max(s.from, Math.min(s.to, s.value + (w.angleDelta.y > 0 ? step : -step)))
            s.dragged = v
            s.released(v)
        }
    }
}
