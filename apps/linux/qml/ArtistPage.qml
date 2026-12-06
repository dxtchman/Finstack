import QtQuick

// An artist: their photo, Play and Shuffle, their most played songs, their albums and the albums they're on.
SongListPage {
    id: pg
    property string artistId: ""
    property var artist: null
    property var albums: []
    property var appearsOn: []
    title: artist ? artist.name || "" : ""
    cover: Theme.image(artist)
    roundCover: true
    placeholder: "person"
    showQueue: false
    alwaysButtons: true
    emptyText: ""
    meta: songs && songs.length ? "Most played" : ""
    Component.onCompleted: core.call("music.artist", { accountId: win.musicAccount, id: artistId }, function(ok, r) {
        if (!ok) { pg.error = r.message; return }
        pg.artist = r.artist || null
        pg.albums = r.albums || []
        pg.appearsOn = r.appearsOn || []
        pg.songs = (r.topSongs || []).slice(0, 10)
    })
    onPlay: function(song) {
        if (song) win.playIds(songs.map(function(s) { return s.id }), song.id, false)
        else win.playWhich({ artistId: pg.artistId }, "", false)
    }
    onShuffle: win.playWhich({ artistId: pg.artistId }, "", true)
    footer: Component {
        Column {
            width: parent ? parent.width : 800
            topPadding: 8
            AlbumRow { title: "Albums"; items: pg.albums }
            AlbumRow { title: "Appears on"; items: pg.appearsOn }
        }
    }
}
