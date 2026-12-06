import QtQuick

// Albums, artists or songs as a grid of square covers, a page at a time, with how many there are above and the
// letter scrubber down the right. Under each the name and a dim line (album: artist · year; song: who it's by).
Item {
    id: mg
    property string kind: "albums"          // albums, artists, songs
    property string query: ""
    property string list: ""                // songs: a smart list (favorites, recentlyAdded, recentlyPlayed, mostPlayed)
    property var extra: ({})                // more for the command (a genre's family)
    property bool showCount: true
    property Item header: null
    property var letters: []
    readonly property string method: kind === "artists" ? "music.artists" : kind === "songs" ? "music.songs" : "music.albums"
    readonly property var params: {
        var p = { accountId: win.musicAccount }
        if (kind === "albums") p.sortBy = "name"
        if (kind === "songs" && list === "") p.sortBy = "name"
        if (list !== "") p.list = list
        if (query !== "") p.search = query
        for (var k in extra) p[k] = extra[k]
        return p
    }
    readonly property string key: JSON.stringify(params) + "|" + win.musicVersion
    onKeyChanged: reloadLater.restart()
    Timer { id: reloadLater; interval: 10; onTriggered: mg.reload() }
    Component.onCompleted: reload()
    function reload() {
        grid.method = method
        grid.params = params
        grid.reset()
        if (query !== "" || list !== "") { letters = []; return }
        var p = { accountId: win.musicAccount, kind: kind }
        for (var k in extra) p[k] = extra[k]
        var asked = key
        core.call("music.letters", p, function(ok, r) { if (ok && asked === mg.key) mg.letters = r.letters || [] })
    }
    function emptyText() {
        if (query !== "") return "Nothing matches “" + query + "”."
        if (list === "favorites") return "No favorite songs yet."
        if (list === "recentlyPlayed" || list === "mostPlayed") return "Nothing played yet."
        return "Nothing here yet."
    }

    Text {
        id: countLine
        visible: mg.showCount && grid.total > 0
        x: 20
        height: visible ? 22 : 0
        text: Theme.plural(grid.total, mg.kind === "songs" ? "song" : mg.kind === "artists" ? "artist" : "album", mg.kind === "songs" ? "songs" : mg.kind === "artists" ? "artists" : "albums")
        color: Theme.dim
        font.pixelSize: Theme.labelMedium
        font.weight: Font.Medium
    }
    PagedGrid {
        id: grid
        anchors { left: parent.left; right: parent.right; top: countLine.bottom; topMargin: 4; bottom: parent.bottom }
        pageSize: 200
        minCell: 170
        gapX: mg.kind === "albums" ? 12 : 14
        gapY: 16
        aspect: 1
        textRoom: mg.kind === "artists" ? 28 : 44
        scrubbed: scrubber.visible
        delegate: Item {
            id: cell
            width: grid.artW
            height: grid.cellHeight
            readonly property var it: { grid.version; return grid.at(index) }
            readonly property bool playing: mg.kind === "songs" && !!it && !!win.music.song && win.music.song.id === it.id
            Component.onCompleted: grid.need(index)
            Cover {
                id: art
                width: parent.width
                height: width
                source: Theme.image(cell.it)
                placeholder: mg.kind === "artists" ? "person" : "music"
            }
            Text {
                id: name
                anchors { top: art.bottom; topMargin: 6; left: parent.left; right: menuButton.visible ? menuButton.left : parent.right }
                text: cell.it ? cell.it.name || "" : ""
                color: Theme.text
                font.pixelSize: Theme.bodyMedium
                font.weight: cell.playing ? Font.DemiBold : Font.Normal
                elide: Text.ElideRight
            }
            Text {
                anchors { top: name.bottom; left: parent.left; right: name.right }
                visible: mg.kind !== "artists"
                text: !cell.it ? "" : mg.kind === "songs" ? Theme.artistOf(cell.it) : [cell.it.albumArtist || "", cell.it.year > 0 ? String(cell.it.year) : ""].filter(function(s) { return s !== "" }).join(" · ")
                color: Theme.dim
                font.pixelSize: Theme.bodySmall
                elide: Text.ElideRight
            }
            Press {
                target: art
                anchors { left: parent.left; right: parent.right; top: parent.top; bottom: parent.bottom; bottomMargin: grid.gapY }
                hoverScale: 1.04
                pressScale: 0.95
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onClicked: function(m) {
                    if (!cell.it) return
                    if (m && m.button === Qt.RightButton) { if (mg.kind === "songs") win.songMenu(art, m.x, m.y, cell.it, {}); return }
                    if (mg.kind === "albums") win.openAlbum(cell.it.id)
                    else if (mg.kind === "artists") win.openArtist(cell.it.id)
                    else win.playIds(grid.idsAround(index, 50, 450), cell.it.id, false)
                }
            }
            IconButton {
                id: menuButton
                visible: mg.kind === "songs" && !!cell.it
                anchors { right: parent.right; rightMargin: -8; top: art.bottom; topMargin: 2 }
                size: 34
                iconSize: 20
                icon: "more"
                color: Theme.dim
                onClicked: win.songMenu(menuButton, menuButton.width, menuButton.height * 0.7, cell.it, {})
            }
        }
    }
    Text {
        anchors.centerIn: grid
        visible: grid.total === 0 && !win.musicSync && win.musicSyncError === ""
        text: grid.error !== "" ? grid.error : mg.emptyText()
        color: grid.error !== "" ? Theme.error : Theme.dim
        font.pixelSize: Theme.bodyLarge
    }
    Spinner { anchors.centerIn: grid; visible: grid.total < 0; size: 30; stroke: 3 }
    LetterScrubber {
        id: scrubber
        anchors { right: parent.right; top: grid.top; topMargin: 4; bottom: parent.bottom; bottomMargin: win.bottomRoom }
        width: 120
        letters: mg.letters
        onPick: function(start) { grid.need(start); grid.positionViewAtIndex(start, GridView.Beginning) }
    }
}
