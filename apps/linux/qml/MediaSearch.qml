import QtQuick
import QtQuick.Controls

// What the search box finds across every server: films, shows, episodes, collections and people, as rows.
Flickable {
    id: found
    property string query: ""
    property var results: ({})
    property var problems: []
    property bool searching: false
    contentHeight: col.height + win.bottomRoom
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: GlassScrollBar {}
    property real lastY: 0
    onContentYChanged: { win.scrolledBy(contentY - lastY, contentY); lastY = contentY }
    readonly property bool empty: ["movies", "series", "episodes", "collections", "people"].every(function(k) { return !(results[k] && results[k].length) })
    onQueryChanged: run()
    Component.onCompleted: run()
    function run() {
        if (!query) { results = ({}); return }
        var asked = query
        searching = true
        core.call("search", { query: asked }, function(ok, r) {
            if (asked !== query) return
            searching = false
            if (ok) { results = r.results || {}; problems = (r.errors || []).map(function(e) { return e.message }) }
            else { results = ({}); problems = [r.message] }
        })
    }
    Column {
        id: col
        width: found.width
        Item { width: parent.width; height: 80; visible: found.searching && found.empty; Spinner { anchors.centerIn: parent; size: 28 } }
        Text {
            visible: !found.searching && found.empty && found.query !== ""
            padding: 20
            width: parent.width
            text: "Nothing matches “" + found.query + "”."
            color: Theme.dim
            font.pixelSize: Theme.bodyLarge
            wrapMode: Text.WordWrap
        }
        Repeater { model: found.problems; Text { leftPadding: 20; text: modelData; color: Theme.error; font.pixelSize: Theme.bodySmall } }
        ItemRow { title: "Movies"; items: found.results.movies || []; onPicked: function(i) { win.openItem(i) } }
        ItemRow { title: "Shows"; items: found.results.series || []; onPicked: function(i) { win.openItem(i) } }
        ItemRow { title: "Episodes"; wide: true; items: found.results.episodes || []; onPicked: function(i) { win.openItem(i) } }
        ItemRow { title: "Collections"; items: found.results.collections || []; onPicked: function(i) { win.openItem(i) } }
        ItemRow {
            title: "People"
            items: found.results.people || []
            itemHeight: 140
            delegate: PersonCard { item: modelData; onClicked: win.openItem(modelData) }
        }
    }
}
