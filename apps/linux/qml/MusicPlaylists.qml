import QtQuick
import QtQuick.Controls

// Your playlists, A to Z: each with its cover, how many songs and how long.
ListView {
    id: lv
    property string query: ""
    property var items: []
    property bool loaded: false
    property string error: ""
    readonly property string key: query + "|" + win.musicVersion
    onKeyChanged: loadLater.restart()
    Timer { id: loadLater; interval: 10; onTriggered: lv.load() }
    Component.onCompleted: load()
    function load() {
        var asked = key
        var p = { accountId: win.musicAccount, limit: 500 }
        if (query !== "") p.search = query
        core.call("music.playlists", p, function(ok, r) {
            if (asked !== lv.key) return
            loaded = true
            if (ok) { items = r.items || []; error = "" } else error = r.message
        })
    }
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    bottomMargin: win.bottomRoom
    model: items
    ScrollBar.vertical: GlassScrollBar {}
    property real lastY: 0
    onContentYChanged: { win.scrolledBy(contentY - lastY, contentY - originY); lastY = contentY }
    header: Text {
        visible: lv.items.length > 0
        x: 20
        height: visible ? 22 : 0
        text: Theme.plural(lv.items.length, "playlist", "playlists")
        color: Theme.dim
        font.pixelSize: Theme.labelMedium
        font.weight: Font.Medium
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
        visible: lv.loaded && lv.items.length === 0
        width: parent.width - 40
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        text: lv.error !== "" ? lv.error : lv.query !== "" ? "Nothing matches “" + lv.query + "”." : "No playlists yet. Add songs to one from a song's menu."
        color: lv.error !== "" ? Theme.error : Theme.dim
        font.pixelSize: Theme.bodyLarge
    }
}
