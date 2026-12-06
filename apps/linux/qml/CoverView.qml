import QtQuick

// The cover as Sonicwave shows it: a record that spins while the song plays, or the square cover, with the visualizer
// round it (a ring of bars round the record, a border of bars round the square) when it's on. A square that always
// fits its space, a little under the full width. Click to switch between the record and the square; hold (or
// right-click) to turn the visualizer off or on.
Item {
    id: cv
    property string url: ""
    property bool playing: false
    property bool disc: true
    property bool pulse: true
    property real speed: 1
    property var palette: [Theme.accent]
    property var levels: []
    property real bass: 0
    property int frame: 0
    signal toggle()
    signal togglePulse()
    readonly property real side: Math.max(40, Math.min(width * 0.88, height) - (pulse ? 28 : 0))
    readonly property real corner: 18

    VizRing {
        anchors.centerIn: parent
        width: cv.side + 28
        height: width
        visible: cv.pulse
        side: cv.side
        round: cv.disc
        corner: cv.corner
        palette: cv.palette
        levels: cv.levels
        bass: cv.bass
        frame: cv.frame
    }
    Item {
        anchors.centerIn: parent
        width: cv.side
        height: cv.side
        SpinningDisc {
            anchors.fill: parent
            url: cv.url
            playing: cv.playing
            speed: cv.speed
            opacity: cv.disc ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: 300 } }
        }
        SmoothArt {
            anchors.fill: parent
            url: cv.url
            radius: cv.corner
            opacity: cv.disc ? 0 : 1
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: 300 } }
        }
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            pressAndHoldInterval: 500
            property bool held: false
            onPressed: held = false
            onPressAndHold: { held = true; cv.togglePulse() }
            onClicked: function(m) {
                if (m && m.button === Qt.RightButton) cv.togglePulse()
                else if (!held) cv.toggle()
            }
        }
    }
}
