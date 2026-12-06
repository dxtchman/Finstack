import QtQuick

// A question or a few choices in a glass panel over the window; a click outside or Escape closes it.
Item {
    id: dlg
    property string title: ""
    property string text: ""
    property bool isOpen: false
    property real panelWidth: 440
    default property alias content: body.data
    property alias buttons: buttonRow.data
    // Drawn over the whole window, outside the page its glass shows (wherever it's declared).
    parent: win.contentItem
    anchors.fill: parent
    visible: isOpen || panel.opacity > 0.01
    z: 60
    function open() { isOpen = true }
    function close() { isOpen = false }
    // Escape (in Main) closes the one open; the blurred copy covers the whole page while one is.
    onIsOpenChanged: {
        win.openDialogs += isOpen ? 1 : -1
        if (isOpen) win.openDialog = dlg
        else if (win.openDialog === dlg) win.openDialog = null
    }
    Component.onDestruction: if (isOpen) win.openDialogs -= 1
    Rectangle {
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, dlg.isOpen ? 0.4 : 0)
        Behavior on color { ColorAnimation { duration: 160 } }
        MouseArea { anchors.fill: parent; enabled: dlg.isOpen; onPressed: dlg.close(); onWheel: {} }
    }
    FloatingGlass {
        id: panel
        source: win.glassSource
        anchors.centerIn: parent
        width: Math.min(dlg.panelWidth, dlg.width - 48)
        height: col.height + 44
        radius: 28
        tint: Theme.surfaceHigh
        tintAlpha: 0.55
        shadowSize: 30
        scale: dlg.isOpen ? 1 : 0.9
        opacity: dlg.isOpen ? 1 : 0
        Behavior on scale { SpringAnimation { spring: 4.5; damping: 0.5; epsilon: 0.002 } }
        Behavior on opacity { NumberAnimation { duration: 150 } }
        MouseArea { anchors.fill: parent }
        Column {
            id: col
            x: 24
            y: 22
            width: parent.width - 48
            spacing: 10
            Text { visible: dlg.title !== ""; width: parent.width; text: dlg.title; color: Theme.text; font.pixelSize: Theme.titleLarge; font.weight: Font.Bold; wrapMode: Text.WordWrap }
            Text { visible: dlg.text !== ""; width: parent.width; text: dlg.text; color: Theme.dim; font.pixelSize: Theme.bodyMedium; wrapMode: Text.WordWrap }
            Column { id: body; width: parent.width; spacing: 10 }
            Row {
                id: buttonRow
                anchors.right: parent.right
                topPadding: 6
                spacing: 8
                layoutDirection: Qt.RightToLeft
            }
        }
    }
}
