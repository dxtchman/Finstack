import QtQuick

// The song's loudness as bars: what has played in the song's colours, the rest dim. Click or drag to seek.
Item {
    id: wf
    property var bars: []
    property real fraction: 0
    property var played: null          // function(f) → colour
    signal drag(real f)
    signal dropped(real f)
    Row {
        anchors.fill: parent
        Repeater {
            model: wf.bars.length
            Item {
                width: wf.width / Math.max(1, wf.bars.length)
                height: wf.height
                readonly property real f: index / Math.max(1, wf.bars.length - 1)
                Rectangle {
                    anchors.centerIn: parent
                    width: Math.max(1, parent.width * 0.62)
                    height: Math.max(2, Math.min(1, Math.max(0.04, wf.bars[index])) * parent.height)
                    radius: width / 2
                    color: parent.f <= wf.fraction && wf.played ? wf.played(parent.f) : Theme.alpha(Theme.dim, 0.28)
                }
            }
        }
    }
    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        preventStealing: true
        function at(x) { return Math.max(0, Math.min(1, x / wf.width)) }
        onPressed: function(m) { wf.drag(at(m.x)) }
        onPositionChanged: function(m) { if (pressed) wf.drag(at(m.x)) }
        onReleased: function(m) { wf.dropped(at(m.x)) }
    }
}
