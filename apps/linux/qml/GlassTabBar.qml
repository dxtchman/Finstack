import QtQuick

// The tab bar, after Apple's Liquid Glass: a floating capsule of clear glass with Media, Music and Profile; the
// chosen tab full white, the others dimmer. While scrolled down it shrinks to its icons.
FloatingGlass {
    id: bar
    property bool compact: false
    source: win.glassSource
    height: compact ? Theme.barHeightCompact : Theme.barHeight
    Behavior on height { SpringAnimation { spring: 5; damping: 0.45; epsilon: 0.2 } }

    Row {
        anchors.fill: parent
        anchors.margins: 4
        Repeater {
            model: win.tabs
            Item {
                id: slot
                readonly property bool chosen: modelData.id === win.currentTab
                width: (bar.width - 8) / Math.max(1, win.tabs.length)
                height: parent.height
                // Under the mouse, a lens of brighter glass.
                GlassCard {
                    anchors.fill: parent
                    lens: true
                    opacity: press.containsMouse ? (press.pressed ? 0.9 : 0.55) : 0
                    Behavior on opacity { NumberAnimation { duration: 160 } }
                }
                Column {
                    anchors.centerIn: parent
                    spacing: 1
                    Icon {
                        anchors.horizontalCenter: parent.horizontalCenter
                        name: modelData.icon
                        size: bar.compact ? 22 : 24
                        color: slot.chosen ? Theme.text : Theme.alpha(Theme.text, 0.62)
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        visible: !bar.compact
                        text: modelData.title
                        color: slot.chosen ? Theme.text : Theme.alpha(Theme.text, 0.62)
                        font.pixelSize: 11
                        font.weight: slot.chosen ? Font.DemiBold : Font.Medium
                    }
                }
                Press { id: press; onClicked: win.tab = modelData.id }
            }
        }
    }
}
