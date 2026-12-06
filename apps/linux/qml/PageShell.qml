import QtQuick

// A page opened over the tabs (an album, a film's details, the player...): it slides in and fades up over what was
// there, and slides out again when going back. The page itself goes in [holder].
Item {
    id: shell
    property string kind: ""
    property var props: ({})              // what it was opened with (to open it again after a restart)
    property Item content: null
    property alias holder: holder
    property bool shown: false
    property bool covered: false
    property bool leaving: false
    anchors.fill: parent
    opacity: shown && !covered ? 1 : 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: 230; easing.type: Easing.OutCubic } }
    property real shift: shown ? (covered ? -28 : 0) : 36
    Behavior on shift { NumberAnimation { duration: 260; easing.type: Easing.OutCubic } }
    transform: Translate { x: shell.shift }
    function leave() {
        leaving = true
        shown = false
        gone.start()
    }
    Timer { id: gone; interval: 300; onTriggered: shell.destroy() }
    Item { id: holder; anchors.fill: parent }
}
