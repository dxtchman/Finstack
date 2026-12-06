import QtQuick

// A sideways row of chips, 8 px apart (the wheel scrolls it sideways); the chosen one is kept in view.
ListView {
    id: row
    property int current: -1
    orientation: ListView.Horizontal
    spacing: 8
    leftMargin: 16
    rightMargin: 16
    clip: true
    interactive: false
    boundsBehavior: Flickable.StopAtBounds
    highlightMoveDuration: 250
    onCurrentChanged: if (current >= 0) positionLater.restart()
    Timer { id: positionLater; interval: 1; onTriggered: row.positionViewAtIndex(row.current, ListView.Contain) }
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.NoButton
        onWheel: function(w) {
            var d = Math.abs(w.angleDelta.x) > Math.abs(w.angleDelta.y) ? w.angleDelta.x : w.angleDelta.y
            var max = Math.max(-row.leftMargin, row.contentWidth - row.width + row.rightMargin)
            row.contentX = Math.max(-row.leftMargin, Math.min(max, row.contentX - d))
        }
    }
}
