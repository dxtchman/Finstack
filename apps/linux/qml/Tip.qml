import QtQuick

// A small label under a button after the mouse rests on it ("Settings", "Refresh"), drawn over the window.
Item {
    id: tip
    property Item target: parent
    property string text: ""
    property bool shown: false
    z: 70
    visible: opacity > 0.01
    opacity: shown ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 140 } }
    width: label.implicitWidth + 20
    height: label.implicitHeight + 10
    function place() {
        if (!target) return
        parent = win.contentItem
        var p = target.mapToItem(win.contentItem, target.width / 2, target.height + 6)
        x = Math.max(8, Math.min(win.width - width - 8, p.x - width / 2))
        y = p.y + height > win.height - 8 ? target.mapToItem(win.contentItem, 0, 0).y - height - 6 : p.y
    }
    Timer { id: wait; interval: 650; onTriggered: { tip.place(); tip.shown = true } }
    function hover(on) {
        if (on && text !== "") wait.restart()
        else { wait.stop(); shown = false }
    }
    Rectangle {
        anchors.fill: parent
        radius: 8
        color: Theme.alpha(Theme.surfaceHigh, 0.96)
        border.width: 1
        border.color: Qt.rgba(1, 1, 1, 0.12)
    }
    Text { id: label; anchors.centerIn: parent; text: tip.text; color: Theme.text; font.pixelSize: Theme.labelMedium }
}
