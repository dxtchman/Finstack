import QtQuick
import QtQuick.Controls

// The genres every song is filed under, as tiles in each genre's colours, A to Z with the letter scrubber; the
// search box finds them by name.
Item {
    id: mg
    property string query: ""
    property var genres: null
    readonly property var shown: {
        if (!genres) return []
        var q = query.toLowerCase()
        return genres.filter(function(g) { return q === "" || String(g.name).toLowerCase().indexOf(q) >= 0 })
                     .sort(function(a, b) { return String(a.name).toLowerCase() < String(b.name).toLowerCase() ? -1 : 1 })
    }
    readonly property var letters: {
        var seen = {}, out = []
        for (var i = 0; i < shown.length; i++) {
            var c = String(shown[i].name).charAt(0).toUpperCase()
            var l = c >= "A" && c <= "Z" ? c : "#"
            if (seen[l] === undefined) { seen[l] = i; out.push({ letter: l, start: i }) }
        }
        return out
    }
    readonly property string key: win.musicAccount + "|" + win.musicVersion
    onKeyChanged: load()
    Component.onCompleted: load()
    function load() {
        core.call("music.genres", { accountId: win.musicAccount }, function(ok, r) { mg.genres = ok ? (r.genres || []) : [] })
    }
    Text {
        id: countLine
        visible: mg.shown.length > 0
        x: 20
        height: visible ? 22 : 0
        text: Theme.plural(mg.shown.length, "genre", "genres")
        color: Theme.dim
        font.pixelSize: Theme.labelMedium
        font.weight: Font.Medium
    }
    GridView {
        id: grid
        anchors { left: parent.left; right: parent.right; top: countLine.bottom; topMargin: 4; bottom: parent.bottom }
        readonly property real pad: 16
        readonly property real padRight: 34
        readonly property real gap: 10
        readonly property int columns: Math.max(1, Math.floor((width - pad - padRight + gap) / (170 + gap)))
        readonly property real tileW: Math.floor((width - pad - padRight - (columns - 1) * gap) / columns)
        cellWidth: tileW + gap
        cellHeight: 86 + gap
        leftMargin: pad
        bottomMargin: win.bottomRoom
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: mg.shown
        property real lastY: 0
        onContentYChanged: { win.scrolledBy(contentY - lastY, contentY - originY); lastY = contentY }
        delegate: Item {
            width: grid.tileW
            height: 86
            Rectangle {
                id: tile
                anchors.fill: parent
                radius: Theme.cardRadius
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: Theme.hex(modelData.c1, "#444") }
                    GradientStop { position: 1; color: Theme.hex(modelData.c2, "#222") }
                }
                Column {
                    x: 14
                    y: 14
                    width: parent.width - 28
                    Text { width: parent.width; text: modelData.name || ""; color: "white"; font.pixelSize: Theme.titleMedium; font.weight: Font.Bold; elide: Text.ElideRight; maximumLineCount: 2; wrapMode: Text.WordWrap }
                    Text { text: (modelData.songs || 0) + " songs · " + (modelData.albums || 0) + " albums"; color: Qt.rgba(1, 1, 1, 0.8); font.pixelSize: Theme.bodySmall }
                }
            }
            Press { target: tile; hoverScale: 1.03; pressScale: 0.95; onClicked: win.open("genre", { family: modelData.id, genre: modelData.name || "" }) }
        }
    }
    Spinner { anchors.centerIn: grid; visible: mg.genres === null; size: 30; stroke: 3 }
    Text {
        anchors.centerIn: grid
        visible: mg.genres !== null && mg.shown.length === 0
        text: mg.query !== "" ? "No genre matches “" + mg.query + "”." : "No genres yet. They come with the next copy of the library."
        color: Theme.dim
        font.pixelSize: Theme.bodyLarge
    }
    LetterScrubber {
        anchors { right: parent.right; top: grid.top; topMargin: 4; bottom: parent.bottom; bottomMargin: win.bottomRoom }
        width: 120
        letters: mg.query === "" ? mg.letters : []
        onPick: function(start) { grid.positionViewAtIndex(start, GridView.Beginning) }
    }
}
