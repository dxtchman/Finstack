import QtQuick

// A new version, offered once in glass at the top of the window: ready to restart into, or (where Firefin can't
// replace itself) out, with a link to it. Later closes it, and so does half a minute; Profile's Updates card keeps it.
FloatingGlass {
    id: banner
    readonly property var u: win.update || ({})
    property bool shown: win.updateBanner
    source: win.glassSource
    anchors.horizontalCenter: parent.horizontalCenter
    // Under a message, when one shows.
    y: shown ? (win.problem !== "" ? 82 : 18) : -height - 20
    Behavior on y { SpringAnimation { spring: 4; damping: 0.45; epsilon: 0.3 } }
    visible: y > -height - 10
    width: Math.min(win.width - 48, row.width + 28)
    height: 56
    radius: 28
    tintAlpha: 0.4
    z: 55
    Timer { interval: 30000; running: banner.shown; onTriggered: win.updateBanner = false }
    MouseArea { anchors.fill: parent }  // a click on the glass doesn't reach the page under it
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 10
        leftPadding: 8
        Icon { anchors.verticalCenter: parent.verticalCenter; name: "arrowDown"; size: 20; color: Theme.text }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            rightPadding: 6
            text: "Firefin " + (banner.u.latest || "") + (win.updateReady ? " is ready" : " is out")
            color: Theme.text
            font.pixelSize: Theme.bodyMedium
            font.weight: Font.Medium
        }
        PillButton {
            anchors.verticalCenter: parent.verticalCenter
            height: 36
            pad: 16
            text: win.updateReady ? "Restart to update" : "Download"
            onClicked: {
                win.updateBanner = false
                if (win.updateReady) core.restartToUpdate()
                else Qt.openUrlExternally(banner.u.page)
            }
        }
        PillButton { anchors.verticalCenter: parent.verticalCenter; height: 36; pad: 14; kind: "text"; text: "Later"; onClicked: win.updateBanner = false }
    }
}
