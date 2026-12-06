import QtQuick
import QtQuick.Controls

// Your playlists: the ones the DJ made from a sentence first (newest first, as For You has them), then the server's,
// A to Z: each with its cover, how many songs and how long.
ListView {
    id: lv
    property string query: ""
    property var items: []
    property var dj: []                   // made by the DJ (music.playlists' dj)
    property int total: 0
    property bool loaded: false
    property string error: ""
    readonly property string key: query + "|" + win.musicVersion
    onKeyChanged: loadLater.restart()
    // Shown again: a playlist the DJ just made on For You is there.
    onVisibleChanged: if (visible && loaded) loadLater.restart()
    Timer { id: loadLater; interval: 10; onTriggered: lv.load() }
    Component.onCompleted: load()
    function load() {
        var asked = key
        var p = { accountId: win.musicAccount, limit: 500 }
        if (query !== "") p.search = query
        core.call("music.playlists", p, function(ok, r) {
            if (asked !== lv.key) return
            loaded = true
            if (ok) { items = r.items || []; dj = r.dj || []; total = r.total || items.length; error = "" } else error = r.message
        })
    }
    function openDj(p) {
        win.open("songs", { fetch: "music.prompt.songs", fetchId: p.id, title: p.name || "", subtitle: p.summary || "", covers: p.covers || [] })
    }
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    bottomMargin: win.bottomRoom
    model: items
    ScrollBar.vertical: GlassScrollBar {}
    property real lastY: 0
    onContentYChanged: { win.scrolledBy(contentY - lastY, contentY - originY); lastY = contentY }
    header: Column {
        width: lv.width
        Text {
            visible: lv.items.length + lv.dj.length > 0
            x: 20
            height: visible ? 22 : 0
            text: Theme.plural(lv.total + lv.dj.length, "playlist", "playlists")
            color: Theme.dim
            font.pixelSize: Theme.labelMedium
            font.weight: Font.Medium
        }
        Text {
            visible: lv.dj.length > 0
            x: 20
            height: visible ? 34 : 0
            verticalAlignment: Text.AlignBottom
            bottomPadding: 6
            text: "Made by the DJ"
            color: Theme.text
            font.pixelSize: Theme.titleMedium
            font.weight: Font.DemiBold
        }
        Repeater {
            model: lv.dj
            delegate: Item {
                id: djRow
                width: lv.width
                height: 68
                readonly property var covers: modelData.covers || []
                Rectangle {
                    anchors { fill: parent; leftMargin: 8; rightMargin: 8 }
                    radius: 14
                    color: Qt.rgba(1, 1, 1, djPress.pressed ? 0.08 : (djPress.containsMouse ? 0.045 : 0))
                }
                // Four of its covers in a square, as its mix card has them (one when it has fewer).
                Item {
                    id: djArt
                    x: 16
                    width: 52
                    height: 52
                    anchors.verticalCenter: parent.verticalCenter
                    Grid {
                        visible: djRow.covers.length >= 4
                        columns: 2
                        Repeater {
                            model: 4
                            Cover {
                                width: 26
                                height: 26
                                radius: 3
                                placeholder: "queue"
                                source: index < djRow.covers.length ? djRow.covers[index] : ""
                            }
                        }
                    }
                    Cover {
                        visible: djRow.covers.length < 4
                        anchors.fill: parent
                        radius: 6
                        placeholder: "queue"
                        source: djRow.covers.length > 0 ? djRow.covers[0] : ""
                    }
                }
                Column {
                    anchors { left: djArt.right; leftMargin: 14; right: parent.right; rightMargin: 20; verticalCenter: parent.verticalCenter }
                    Text { width: parent.width; text: modelData.name || ""; color: Theme.text; font.pixelSize: Theme.titleSmall; font.weight: Font.Medium; elide: Text.ElideRight }
                    Text {
                        width: parent.width
                        text: [Theme.plural(Math.max(0, modelData.childCount || 0), "song", "songs"), Theme.runtime(modelData.runtimeMs)].filter(function(s) { return s !== "" }).join("  ·  ")
                        color: Theme.dim
                        font.pixelSize: Theme.bodySmall
                        elide: Text.ElideRight
                    }
                }
                Press { id: djPress; target: null; onClicked: lv.openDj(modelData) }
            }
        }
        Text {
            visible: lv.dj.length > 0 && lv.items.length > 0
            x: 20
            height: visible ? 40 : 0
            verticalAlignment: Text.AlignBottom
            bottomPadding: 6
            text: "On your server"
            color: Theme.text
            font.pixelSize: Theme.titleMedium
            font.weight: Font.DemiBold
        }
    }
    delegate: Item {
        width: lv.width
        height: 68
        Rectangle {
            anchors { fill: parent; leftMargin: 8; rightMargin: 8 }
            radius: 14
            color: Qt.rgba(1, 1, 1, press.pressed ? 0.08 : (press.containsMouse ? 0.045 : 0))
        }
        Cover { id: art; x: 16; width: 52; height: 52; anchors.verticalCenter: parent.verticalCenter; source: Theme.image(modelData); placeholder: "queue"; radius: 6 }
        Column {
            anchors { left: art.right; leftMargin: 14; right: parent.right; rightMargin: 20; verticalCenter: parent.verticalCenter }
            Text { width: parent.width; text: modelData.name || ""; color: Theme.text; font.pixelSize: Theme.titleSmall; font.weight: Font.Medium; elide: Text.ElideRight }
            Text {
                text: [Theme.plural(Math.max(0, modelData.childCount || 0), "song", "songs"), Theme.runtime(modelData.runtimeMs)].filter(function(s) { return s !== "" }).join("  ·  ")
                color: Theme.dim
                font.pixelSize: Theme.bodySmall
            }
        }
        Press { id: press; target: null; onClicked: win.open("songs", { playlistId: modelData.id, title: modelData.name || "", covers: [Theme.image(modelData)] }) }
    }
    Text {
        anchors.centerIn: parent
        visible: lv.loaded && lv.items.length === 0 && lv.dj.length === 0
        width: parent.width - 40
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        text: lv.error !== "" ? lv.error : lv.query !== "" ? "Nothing matches “" + lv.query + "”." : "No playlists yet. Add songs to one from a song's menu, or ask the DJ for one on For You."
        color: lv.error !== "" ? Theme.error : Theme.dim
        font.pixelSize: Theme.bodyLarge
    }
}
