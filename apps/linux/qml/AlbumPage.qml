import QtQuick

// An album: its cover, name, artist (to their page) and year, Play, Shuffle and Add to queue, then its songs by
// disc and track.
SongListPage {
    id: pg
    property string albumId: ""
    property var album: null
    title: album ? album.name || "" : ""
    subtitle: album ? album.albumArtist || Theme.artistOf(album) : ""
    subtitleLink: Theme.albumArtistId(album)
    cover: Theme.image(album)
    numbered: true
    showAlbum: false
    meta: {
        var out = []
        if (album && album.year > 0) out.push(String(album.year))
        if (songs) {
            out.push(Theme.plural(songs.length, "song", "songs"))
            var ms = 0
            songs.forEach(function(s) { ms += s.runtimeMs || 0 })
            if (Theme.runtime(ms)) out.push(Theme.runtime(ms))
        }
        return out.join("  ·  ")
    }
    Component.onCompleted: core.call("music.album", { accountId: win.musicAccount, id: albumId }, function(ok, r) {
        if (!ok) { pg.error = r.message; return }
        pg.album = r.album || null
        pg.songs = r.songs || []
    })
    onPlay: function(song) { win.playWhich({ albumId: pg.albumId }, song ? song.id : "", false) }
    onShuffle: win.playWhich({ albumId: pg.albumId }, "", true)
    onQueue: win.queueWhich({ albumId: pg.albumId }, false)
}
