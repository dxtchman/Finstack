import QtQuick
import QtQuick.Controls

// A thin scroll bar that shows while scrolling or under the mouse.
ScrollBar {
    id: bar
    padding: 3
    minimumSize: 0.06
    contentItem: Rectangle {
        implicitWidth: bar.hovered || bar.pressed ? 8 : 5
        implicitHeight: implicitWidth
        radius: width / 2
        color: Qt.rgba(1, 1, 1, bar.pressed ? 0.5 : 0.28)
        opacity: bar.policy === ScrollBar.AlwaysOn || (bar.active && bar.size < 1) ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 250 } }
        Behavior on implicitWidth { NumberAnimation { duration: 120 } }
    }
    background: Item {}
}
