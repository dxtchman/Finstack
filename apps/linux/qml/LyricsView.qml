import QtQuick

// Lyrics in place of the record: timed ones follow the song (click a line to go there); words-only ones just scroll.
Item {
    id: lv
    property var lines: []
    property bool timed: false
    property int current: -1
    property color accent: Theme.accent
    property string source: ""
    signal seek(real ms)
    onCurrentChanged: if (current >= 0 && !list.moving) list.positionViewAtIndex(Math.max(0, current - 2), ListView.Beginning)
    ListView {
        id: list
        anchors { left: parent.left; right: parent.right; top: parent.top; bottom: sourceText.top; bottomMargin: 6 }
        clip: true
        topMargin: 24
        bottomMargin: 24
        model: lv.lines
        boundsBehavior: Flickable.StopAtBounds
        highlightMoveDuration: 400
        delegate: Text {
            width: list.width
            topPadding: lv.timed ? 8 : 3
            bottomPadding: lv.timed ? 8 : 3
            text: modelData.text || "♪"
            wrapMode: Text.WordWrap
            font.pixelSize: lv.timed ? 24 : Theme.titleMedium
            font.weight: index === lv.current ? Font.Bold : Font.DemiBold
            color: index === lv.current ? lv.accent : (lv.timed && index < lv.current ? Qt.rgba(1, 1, 1, 0.55) : lv.timed ? Qt.rgba(1, 1, 1, 0.35) : Theme.text)
            MouseArea {
                anchors.fill: parent
                enabled: lv.timed && modelData.timeMs >= 0
                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                onClicked: lv.seek(modelData.timeMs)
            }
        }
    }
    Text {
        id: sourceText
        anchors.bottom: parent.bottom
        text: lv.source === "lrclib" ? "Lyrics from LRCLIB" : lv.source === "server" ? "Lyrics from your server" : ""
        color: Theme.dim
        font.pixelSize: Theme.labelSmall
    }
}
