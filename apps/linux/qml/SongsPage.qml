import QtQuick

// A list of songs from the core, played in that order: a mix, a playlist made from a sentence, song radio, Sonic
// radio, an Instant mix, or one of your playlists (which you can also take songs out of, or delete).
SongListPage {
    id: pg
    property string fetch: ""             // music.mix, music.prompt.songs, music.radio, music.sonicRadio, music.instantMix
    property string fetchId: ""
    property string playlistId: ""
    property var covers: []
    property string c1: ""
    property string c2: ""
    property var playlist: null
    mix: playlistId !== "" ? null : ({ c1: c1, c2: c2, covers: covers.length ? covers : (songs || []).slice(0, 4).map(function(s) { return Theme.image(s) }) })
    cover: playlistId !== "" ? Theme.image(playlist) || (covers.length ? covers[0] : "") : ""
    placeholder: "queue"
    meta: {
        if (!songs) return ""
        var ms = 0
        songs.forEach(function(s) { ms += s.runtimeMs || 0 })
        return [Theme.plural(songs.length, "song", "songs"), Theme.runtime(ms)].filter(function(s) { return s !== "" }).join("  ·  ")
    }
    readonly property var ids: (songs || []).map(function(s) { return s.id })
    function show(r) {
        playlist = r.playlist || null
        if (playlist && playlist.name) title = playlist.name
        songs = r.songs || []
    }
    Component.onCompleted: {
        if (songs) return
        if (playlistId !== "") core.call("music.playlist", { accountId: win.musicAccount, id: playlistId }, function(ok, r) { if (ok) pg.show(r); else pg.error = r.message })
        else core.call(fetch, { accountId: win.musicAccount, id: fetchId }, function(ok, r) { if (ok) pg.songs = r.songs || []; else pg.error = r.message })
    }
    menuFor: playlistId === "" ? null : function(song) {
        return { onRemove: function() {
            core.call("music.playlist.remove", { accountId: win.musicAccount, id: pg.playlistId, entryIds: [song.playlistItemId] }, function(ok, r) {
                if (ok) { pg.show(r); win.musicVersion++ } else win.say(r.message)
            })
        } }
    }
    // One of your playlists, or one the DJ made (deleted from For You's row and Playlists alike).
    readonly property bool madeByDj: playlistId === "" && fetch === "music.prompt.songs"
    extra: playlistId !== "" || madeByDj ? deleteButton : null
    Component {
        id: deleteButton
        PillButton { kind: "text"; text: "Delete playlist"; fontSize: Theme.bodySmall; onClicked: confirmDelete.open() }
    }
    GlassDialog {
        id: confirmDelete
        title: "Delete “" + pg.title + "”?"
        text: pg.madeByDj ? "The DJ made it from what you asked for. The songs stay in your library."
                          : "It's deleted on the server too. The songs stay in your library."
        buttons: [
            PillButton {
                text: "Delete"
                onClicked: {
                    confirmDelete.close()
                    var done = function(ok, r) { if (ok) { win.musicVersion++; win.back() } else win.say(r.message) }
                    if (pg.madeByDj) core.call("music.prompt.delete", { accountId: win.musicAccount, id: pg.fetchId }, done)
                    else core.call("music.playlist.delete", { accountId: win.musicAccount, id: pg.playlistId }, done)
                }
            },
            PillButton { kind: "text"; text: "Keep it"; onClicked: confirmDelete.close() }
        ]
    }
    onPlay: function(song) { win.playIds(ids, song ? song.id : "", false) }
    onShuffle: win.playIds(ids, "", true)
    onQueue: win.queueIds(ids, false)
}
