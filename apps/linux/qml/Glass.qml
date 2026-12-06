import QtQuick
import QtQuick.Layouts
import QtQuick.Shapes
import Qt5Compat.GraphicalEffects

// A frosted panel: translucent white over the backdrop, a light rim, a soft highlight along the top.
Rectangle {
    property bool high: false
    radius: Theme.radius
    color: high ? Theme.panelHigh : Theme.panel
    border.color: Theme.rim
    border.width: 1
    Rectangle {
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 1 }
        height: Math.min(parent.height / 2, 40)
        radius: parent.radius
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.rgba(1, 1, 1, 0.08) }
            GradientStop { position: 1; color: "transparent" }
        }
    }
}
