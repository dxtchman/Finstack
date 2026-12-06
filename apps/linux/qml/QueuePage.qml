import QtQuick
import QtQuick.Controls

// What plays next, in play order (the shuffled order while shuffled): click a song to play it, × takes it out,
// drag the handle to move it; Clear leaves only the song playing.
Item {
    id: pg
    property var queue: ({})
    property var order: []
    property int dragFrom: -1
    property real dragOffset: 0
    readonly property real rowHeight: 64
    readonly property real column: Math.min(900, width - 32)
    property bool scrolled: false
    function show(q) {
        queue = q || {}
        order = queue.entries || []
        if (!scrolled && order.length) {
            scrolled = true
            for (var i = 0; i < order.length; i++) if (order[i].entryId === queue.current) { list.positionViewAtIndex(Math.max(0, i - 1), ListView.Beginning); break }
        }
    }
    function target() { return Math.max(0, Math.min(order.length - 1, dragFrom + Math.round(dragOffset / rowHeight))) }
    function drop() {
        var from = dragFrom, to = target()
        dragFrom = -1
        dragOffset = 0
        if (from < 0 || to === from) return
        var o = order.slice()
        o.splice(to, 0, o.splice(from, 1)[0])
        order = o
        core.call("music.queue.move", { from: from, to: to }, function(ok, r) { if (ok) pg.show(r); else win.say(r.message) })
    }
    Component.onCompleted: core.call("music.queue", {}, function(ok, r) { if (ok) pg.show(r) })
    Connections { target: core; function onEvent(type, data) { if (type === "music.queue" && pg.dragFrom < 0) pg.show(data) } }

    BackBar {
        id: bar
        width: parent.width
        title: "Queue"
        onBack: win.back()
        PillButton { visible: pg.order.length > 1; kind: "text"; text: "Clear"; onClicked: core.call("music.queue.clear", {}, function(ok, r) { if (ok) pg.show(r) }) }
    }
    Text {
        anchors { top: bar.bottom; topMargin: 8; horizontalCenter: parent.horizontalCenter }
        visible: pg.order.length === 0
        text: "Nothing is queued."
        color: Theme.dim
        font.pixelSize: Theme.bodyLarge
    }
    ListView {
        id: list
        anchors { left: parent.left; right: parent.right; top: bar.bottom; bottom: parent.bottom }
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        bottomMargin: win.bottomRoom
        model: pg.order
        interactive: pg.dragFrom < 0
        ScrollBar.vertical: GlassScrollBar {}
        delegate: Item {
            id: row
            width: list.width
            height: pg.rowHeight
            z: dragging ? 5 : 0
            readonly property bool dragging: pg.dragFrom === index
            readonly property var song: modelData.song || {}
            readonly property bool playing: modelData.entryId === pg.queue.current
            readonly property real shift: {
                if (pg.dragFrom < 0 || dragging) return 0
                var t = pg.target()
                if (index > pg.dragFrom && index <= t) return -pg.rowHeight
                if (index >= t && index < pg.dragFrom) return pg.rowHeight
                return 0
            }
            transform: Translate { y: row.dragging ? pg.dragOffset : row.shift; Behavior on y { enabled: !row.dragging; NumberAnimation { duration: 160 } } }
            Item {
                x: (list.width - pg.column) / 2
                width: pg.column
                height: parent.height
                Rectangle {
                    anchors { fill: parent; leftMargin: 8; rightMargin: 8; topMargin: 2; bottomMargin: 2 }
                    radius: 14
                    color: row.dragging ? Theme.alpha(Theme.surfaceHigh, 0.9) : Qt.rgba(1, 1, 1, press.containsMouse ? 0.045 : 0)
                }
                Press { id: press; target: null; onClicked: core.call("music.jump", { entryId: modelData.entryId }, win.musicDone) }
                Cover { id: art; x: 16; width: 44; height: 44; anchors.verticalCenter: parent.verticalCenter; source: Theme.image(row.song); radius: 6 }
                Column {
                    anchors { left: art.right; leftMargin: 12; right: removeButton.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                    Text { width: parent.width; text: row.song.name || ""; color: Theme.text; font.pixelSize: Theme.bodyLarge; font.weight: row.playing ? Font.DemiBold : Font.Normal; elide: Text.ElideRight }
                    Text { width: parent.width; text: Theme.artistOf(row.song); color: Theme.dim; font.pixelSize: Theme.bodySmall; elide: Text.ElideRight }
                }
                IconButton {
                    id: removeButton
                    anchors { right: handle.left; verticalCenter: parent.verticalCenter }
                    icon: "close"
                    iconSize: 20
                    color: Theme.dim
                    onClicked: core.call("music.queue.remove", { entryId: modelData.entryId }, function(ok, r) { if (ok) pg.show(r) })
                }
                Item {
                    id: handle
                    anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    width: 44
                    height: 44
                    Icon { anchors.centerIn: parent; name: "drag"; size: 24; color: Theme.dim }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                        preventStealing: true
                        property real startY: 0
                        onPressed: function(m) { startY = mapToItem(list, m.x, m.y).y; pg.dragFrom = index; pg.dragOffset = 0 }
                        onPositionChanged: function(m) { if (pressed) pg.dragOffset = mapToItem(list, m.x, m.y).y - startY }
                        onReleased: pg.drop()
                        onCanceled: { pg.dragFrom = -1; pg.dragOffset = 0 }
                    }
                }
            }
        }
    }
}
