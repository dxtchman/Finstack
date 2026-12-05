import QtQuick
import QtQuick.Controls

// An album, artist, playlist, genre or mix: its picture and name, Play and Shuffle, then the songs.
Item {
    id: pg
    property var info: ({})
    signal back()
    property var songs: []
    property var albums: []
    property string title: info.title || ""
    property string subtitle: info.subtitle || ""
    property string cover: info.cover || ""

    function load() {
        var a = win.musicAccount, k = info.kind
        var done = function(ok, r) {
            if (!ok) { win.say(r.message); return }
            if (r.album) { title = r.album.name; subtitle = Theme.artistOf(r.album) + (r.album.year > 0 ? "  ·  " + r.album.year : ""); cover = Theme.image(r.album) }
            if (r.artist) { title = r.artist.name; cover = Theme.image(r.artist); albums = r.albums || [] }
            if (r.playlist) { title = r.playlist.name; cover = Theme.image(r.playlist) }
            songs = r.songs || r.topSongs || r.items || []
            if (!cover && songs.length) cover = Theme.image(songs[0])
        }
        if (k === "album") core.call("music.album", { accountId: a, id: info.id }, done)
        else if (k === "artist") core.call("music.artist", { accountId: a, id: info.id }, done)
        else if (k === "playlist") core.call("music.playlist", { accountId: a, id: info.id }, done)
        else if (k === "genre") core.call("music.songs", info.family ? { accountId: a, family: info.family, limit: 500 } : { accountId: a, genre: info.id, limit: 500 }, done)
        else if (k === "mix") core.call("music.mix", { accountId: a, id: info.id }, done)
        else if (k === "prompt") core.call("music.prompt.songs", { accountId: a, id: info.id }, done)
        else if (k === "songs") songs = info.songs || []
    }
    function ids() { return songs.map(function(s) { return s.id }) }
    Component.onCompleted: load()

    ListView {
        id: list
        anchors.fill: parent
        clip: true
        model: songs
        header: Column {
            width: list.width
            spacing: 14
            bottomPadding: 12
            IconButton { glyph: "←"; onClicked: pg.back() }
            Row {
                spacing: 24
                Rectangle {
                    width: 200; height: 200; radius: Theme.radius; color: Theme.panel; clip: true
                    Image { anchors.fill: parent; source: pg.cover; fillMode: Image.PreserveAspectCrop; asynchronous: true }
                    gradient: pg.cover === "" && info.c1 ? g : undefined
                    Gradient { id: g; GradientStop { position: 0; color: info.c1 || Theme.accent } GradientStop { position: 1; color: info.c2 || Theme.accent2 } }
                }
                Column {
                    anchors.bottom: parent.bottom
                    spacing: 8
                    Text { text: pg.title; color: Theme.text; font.pixelSize: 34; font.weight: Font.Bold; width: list.width - 260; wrapMode: Text.WordWrap }
                    Text { text: pg.subtitle; color: Theme.dim; font.pixelSize: 14; width: list.width - 260; wrapMode: Text.WordWrap }
                    Text { text: songs.length + (songs.length === 1 ? " song" : " songs"); color: Theme.dim; font.pixelSize: 13 }
                    Row {
                        spacing: 10
                        Button { text: "▶  Play"; enabled: songs.length > 0; onClicked: win.playIds(pg.ids(), "", false) }
                        Button { text: "⤮  Shuffle"; enabled: songs.length > 0; onClicked: win.playIds(pg.ids(), "", true) }
                    }
                }
            }
            ListView {
                visible: albums.length > 0
                width: parent.width; height: visible ? 230 : 0
                orientation: ListView.Horizontal; spacing: 14; clip: true
                model: albums
                delegate: Poster { item: modelData; square: true; onClicked: win.album = { kind: "album", id: modelData.id } }
            }
        }
        delegate: SongRow {
            song: modelData; number: index + 1; showCover: info.kind !== "album"
            onPlay: win.playIds(pg.ids(), modelData.id, false)
        }
    }
}
