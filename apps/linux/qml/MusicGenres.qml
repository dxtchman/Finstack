import QtQuick
import QtQuick.Controls
import Qt5Compat.GraphicalEffects

// The genres every song is filed under, as tiles in each genre's colours, A to Z with the letter scrubber; the
// search box finds them by name. Above them "Artists for you" (ones you like or might like), and on each tile one
// of that genre's, tilted in the corner: a different set every 4 hours on the clock (music.genreArtists).
Item {
    id: mg
    property string query: ""
    property var genres: null
    property var artists: null             // music.genreArtists
    readonly property var faces: artists && artists.genres ? artists.genres : ({})
    readonly property var row: artists && artists.artists ? artists.artists : []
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
    // "New set at 4 PM" (midnight and noon by name).
    readonly property string nextText: {
        if (!artists || artists.nextHour === undefined) return ""
        var h = artists.nextHour
        return "New set at " + (h === 0 ? "midnight" : h === 12 ? "noon" : h < 12 ? h + " AM" : (h - 12) + " PM")
    }
    readonly property string key: win.musicAccount + "|" + win.musicVersion
    onKeyChanged: load()
    Component.onCompleted: load()
    function load() {
        core.call("music.genres", { accountId: win.musicAccount }, function(ok, r) { mg.genres = ok ? (r.genres || []) : [] })
        loadArtists()
    }
    function loadArtists() {
        core.call("music.genreArtists", { accountId: win.musicAccount }, function(ok, r) {
            if (!ok) return
            mg.artists = r
            // The next set comes on the clock: ask again just after.
            var wait = r.next ? r.next * 1000 - Date.now() + 2000 : 0
            if (wait > 0) { nextSet.interval = Math.min(wait, 4 * 3600 * 1000 + 60000); nextSet.restart() }
        })
    }
    Timer { id: nextSet; repeat: false; onTriggered: mg.loadArtists() }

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
        readonly property real tileH: 100
        readonly property int columns: Math.max(1, Math.floor((width - pad - padRight + gap) / (170 + gap)))
        readonly property real tileW: Math.floor((width - pad - padRight - (columns - 1) * gap) / columns)
        cellWidth: tileW + gap
        cellHeight: tileH + gap
        leftMargin: pad
        bottomMargin: win.bottomRoom
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: mg.shown
        property real lastY: 0
        onContentYChanged: { win.scrolledBy(contentY - lastY, contentY - originY); lastY = contentY }
        // Artists for you: a row of their pictures, with why under each (not while searching).
        header: Item {
            width: grid.width - grid.pad - grid.padRight
            height: visible ? forYouCol.height + 14 : 0
            visible: mg.row.length > 0 && mg.query === ""
            Column {
                id: forYouCol
                width: parent.width
                spacing: 10
                Item {
                    width: parent.width
                    height: 26
                    Text { anchors.verticalCenter: parent.verticalCenter; text: "Artists for you"; color: Theme.text; font.pixelSize: Theme.titleMedium; font.weight: Font.DemiBold }
                    Text { anchors { right: parent.right; verticalCenter: parent.verticalCenter } text: mg.nextText; color: Theme.dim; font.pixelSize: Theme.bodySmall }
                }
                Item {
                    width: parent.width
                    height: 112 + 48
                    ListView {
                        id: artistRow
                        anchors.fill: parent
                        orientation: ListView.Horizontal
                        spacing: 14
                        clip: true
                        interactive: false
                        boundsBehavior: Flickable.StopAtBounds
                        model: mg.row
                        readonly property real maxX: Math.max(0, contentWidth - width)
                        Behavior on contentX { NumberAnimation { duration: 380; easing.type: Easing.OutCubic } }
                        delegate: Item {
                            width: 112
                            height: artistRow.height
                            Cover { id: pic; width: 112; height: 112; radius: 18; source: modelData.image || ""; placeholder: "person" }
                            Text {
                                id: who
                                anchors { top: pic.bottom; topMargin: 6 }
                                width: parent.width
                                text: modelData.name || ""
                                color: Theme.text
                                font.pixelSize: Theme.bodyMedium
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }
                            Text { anchors.top: who.bottom; width: parent.width; text: modelData.why || ""; color: Theme.dim; font.pixelSize: Theme.bodySmall; elide: Text.ElideRight }
                            Press { target: pic; hoverScale: 1.04; pressScale: 0.95; enabled: !!modelData.id; onClicked: win.openArtist(modelData.id) }
                        }
                    }
                    // A sideways wheel (or touchpad) scrolls the row; the up-and-down wheel is the page's.
                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.NoButton
                        onWheel: function(w) {
                            if (Math.abs(w.angleDelta.x) > Math.abs(w.angleDelta.y)) artistRow.contentX = Math.max(0, Math.min(artistRow.maxX, artistRow.contentX - w.angleDelta.x))
                            else w.accepted = false
                        }
                    }
                    HoverHandler { id: rowHover }
                    HeaderButton {
                        x: 4
                        y: 56 - height / 2
                        icon: "left"
                        onArt: true
                        opacity: rowHover.hovered && artistRow.contentX > 1 ? 1 : 0
                        visible: opacity > 0
                        Behavior on opacity { NumberAnimation { duration: 160 } }
                        onClicked: artistRow.contentX = Math.max(0, artistRow.contentX - (artistRow.width - 120))
                    }
                    HeaderButton {
                        anchors.right: parent.right
                        anchors.rightMargin: 4
                        y: 56 - height / 2
                        icon: "right"
                        onArt: true
                        opacity: rowHover.hovered && artistRow.contentX < artistRow.maxX - 1 ? 1 : 0
                        visible: opacity > 0
                        Behavior on opacity { NumberAnimation { duration: 160 } }
                        onClicked: artistRow.contentX = Math.min(artistRow.maxX, artistRow.contentX + (artistRow.width - 120))
                    }
                }
                Text { text: "Genres"; color: Theme.text; font.pixelSize: Theme.titleMedium; font.weight: Font.DemiBold; topPadding: 6 }
            }
        }
        delegate: Item {
            id: cell
            width: grid.tileW
            height: grid.tileH
            readonly property var face: { var f = mg.faces[modelData.id]; return f && f.length ? f[0] : null }
            Item {
                id: tile
                anchors.fill: parent
                // Rounded like the tile: the tilted picture is cut off at its corner.
                layer.enabled: true
                layer.effect: OpacityMask { maskSource: Rectangle { width: tile.width; height: tile.height; radius: Theme.cardRadius } }
                Rectangle {
                    anchors.fill: parent
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0; color: Theme.hex(modelData.c1, "#444") }
                        GradientStop { position: 1; color: Theme.hex(modelData.c2, "#222") }
                    }
                }
                // One of the genre's artists, tilted in the corner as other music apps do it.
                Cover {
                    visible: !!cell.face
                    x: parent.width - width + 14
                    y: parent.height - height + 12
                    width: 74
                    height: 74
                    radius: 8
                    rotation: 22
                    source: cell.face ? cell.face.image || "" : ""
                    placeholder: "person"
                }
                Column {
                    x: 14
                    y: 14
                    width: parent.width * 0.68
                    Text { width: parent.width; text: modelData.name || ""; color: "white"; font.pixelSize: Theme.titleMedium; font.weight: Font.Bold; elide: Text.ElideRight; maximumLineCount: 2; wrapMode: Text.WordWrap }
                    Text { width: parent.width; text: (modelData.songs || 0) + " songs · " + (modelData.albums || 0) + " albums"; color: Qt.rgba(1, 1, 1, 0.8); font.pixelSize: Theme.bodySmall; elide: Text.ElideRight }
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
