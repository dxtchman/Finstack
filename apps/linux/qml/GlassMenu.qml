import QtQuick

// A menu of liquid glass over the window, beside where it was asked for (kept on the screen): it pops in with a
// spring; a click anywhere else, or Escape, closes it. Entries are {text, icon, chosen, action}.
Item {
    id: gm
    property Item source: null
    property bool isOpen: false
    property var entries: []
    property real ax: 0
    property real ay: 0
    property bool alignRight: true
    property real wanted: 210
    visible: isOpen || panel.opacity > 0.01
    z: 50

    function show(x, y, list, right) {
        entries = list
        ax = x
        ay = y
        alignRight = right
        var w = 0
        for (var i = 0; i < list.length; i++) {
            metrics.text = list[i].text
            metrics.font.weight = list[i].chosen ? Font.DemiBold : Font.Normal
            w = Math.max(w, Math.ceil(metrics.width) + (list[i].icon ? 54 : 18) + 22 + (list[i].chosen ? 30 : 0))
        }
        wanted = Math.max(210, Math.min(320, w))
        isOpen = true
    }
    function close() { isOpen = false }
    TextMetrics { id: metrics; font.pixelSize: Theme.bodyLarge; font.weight: Font.DemiBold }

    Rectangle {
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, gm.isOpen ? 0.22 : 0)
        Behavior on color { ColorAnimation { duration: 160 } }
        MouseArea {
            anchors.fill: parent
            enabled: gm.isOpen
            acceptedButtons: Qt.AllButtons
            onPressed: gm.close()
            onWheel: gm.close()
        }
    }
    FloatingGlass {
        id: panel
        source: gm.source
        radius: 26
        tintAlpha: 0.30
        shadowSize: 24
        width: gm.wanted
        height: list.height + 16
        x: Math.max(12, Math.min(gm.width - width - 12, gm.alignRight ? gm.ax - width : gm.ax))
        y: gm.ay + height > gm.height - 12 ? Math.max(12, gm.ay - height) : gm.ay
        transformOrigin: gm.alignRight ? Item.TopRight : Item.TopLeft
        scale: gm.isOpen ? 1 : 0.85
        opacity: gm.isOpen ? 1 : 0
        Behavior on scale { SpringAnimation { spring: 4.5; damping: 0.5; epsilon: 0.002 } }
        Behavior on opacity { NumberAnimation { duration: 150 } }
        MouseArea { anchors.fill: parent; hoverEnabled: true }
        Column {
            id: list
            y: 8
            width: parent.width
            Repeater {
                model: gm.entries
                Item {
                    width: list.width
                    height: 46
                    Rectangle {
                        anchors { fill: parent; leftMargin: 6; rightMargin: 6 }
                        radius: 14
                        color: Qt.rgba(1, 1, 1, press.containsMouse ? 0.09 : 0)
                        Behavior on color { ColorAnimation { duration: 100 } }
                    }
                    Icon {
                        id: icon
                        visible: !!modelData.icon
                        x: 18
                        anchors.verticalCenter: parent.verticalCenter
                        name: modelData.icon || ""
                        size: 22
                    }
                    Text {
                        anchors { left: modelData.icon ? icon.right : parent.left; leftMargin: modelData.icon ? 14 : 18; right: tick.visible ? tick.left : parent.right; rightMargin: tick.visible ? 8 : 18; verticalCenter: parent.verticalCenter }
                        text: modelData.text
                        color: Theme.text
                        font.pixelSize: Theme.bodyLarge
                        font.weight: modelData.chosen ? Font.DemiBold : Font.Normal
                        elide: Text.ElideRight
                    }
                    Icon {
                        id: tick
                        visible: !!modelData.chosen
                        anchors { right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter }
                        name: "check"
                        size: 18
                    }
                    Press {
                        id: press
                        onClicked: {
                            var act = modelData.action
                            gm.close()
                            if (act) act()
                        }
                    }
                }
            }
        }
    }
}
