import QtQuick
import Qt5Compat.GraphicalEffects

// An on/off switch: a glass track that fills white when on, and a round knob that slides with a spring.
Item {
    id: sw
    property bool checked: false
    signal toggled(bool on)
    width: 50
    height: 30
    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: sw.checked ? Theme.accent : Qt.rgba(1, 1, 1, press.containsMouse ? 0.16 : 0.12)
        Behavior on color { ColorAnimation { duration: 160 } }
    }
    Edge { anchors.fill: parent; radius: height / 2; strength: sw.checked ? 0.3 : 0.8 }
    Item {
        width: 24
        height: 24
        y: 3
        x: sw.checked ? sw.width - width - 3 : 3
        Behavior on x { SpringAnimation { spring: 5; damping: 0.45; epsilon: 0.2 } }
        RectangularGlow { anchors.fill: parent; glowRadius: 4; spread: 0; color: Qt.rgba(0, 0, 0, 0.35); cornerRadius: 12 + glowRadius }
        Rectangle { anchors.fill: parent; radius: 12; color: sw.checked ? Theme.accentInk : "#F5F5F7" }
    }
    Press { id: press; onClicked: sw.toggled(!sw.checked) }
}
