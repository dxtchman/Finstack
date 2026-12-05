import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs

// Music, one section at a time (the sidebar picks it): For You, songs, albums, artists, playlists, genres, the
// songs on this computer, internet radio, and search.
Item {
    id: mp
    property string section: "foryou"
    property var items: []
    property int total: 0
    property bool loading: false
    property var mixes: []
    property var prompts: []
    property var localFolders: []
    property var localSongs: []
    property var found: ({})
    readonly property string acct: win.musicAccount

    function titleOf(s) {
        return { foryou: "For You", songs: "Songs", albums: "Albums", artists: "Artists", playlists: "Playlists", genres: "Genres",
                 local: "On this computer", radio: "Radio", search: "Search" }[s] || "Music"
    }
    function load(more) {
        if (!acct && section !== "local" && section !== "radio") return
        var start = more ? items.length : 0
        if (more && items.length >= total) return
        loading = true
        var cmd = { songs: "music.songs", albums: "music.albums", artists: "music.artists", playlists: "music.playlists" }[section]
        if (cmd) {
            core.call(cmd, { accountId: acct, start: start, limit: 200 }, function(ok, r) {
                loading = false
                if (!ok) { win.say(r.message); return }
                items = more ? items.concat(r.items) : r.items
                total = r.total || items.length
            })
        } else if (section === "foryou") {
            core.call("music.forYou", { accountId: acct }, function(ok, r) { loading = false; if (ok) mixes = r.mixes })
            core.call("music.prompts", { accountId: acct }, function(ok, r) { if (ok) prompts = r.prompts })
        } else if (section === "genres") {
            core.call("music.genres", { accountId: acct }, function(ok, r) { loading = false; if (ok) items = r.genres || r.items || [] })
        } else if (section === "local") {
            var f = core.callNow("settings.get", { key: "local.folders", default: [] })
            localFolders = f || []
            localSongs = core.scanFolders(localFolders)
            loading = false
        } else if (section === "radio") {
            core.call("radio.favorites", {}, function(ok, r) { loading = false; if (ok) items = r.stations || [] })
        } else loading = false
    }
    function makePlaylist(text) {
        if (!text.trim()) return
        core.call("music.prompt", { accountId: acct, text: text }, function(ok, r) {
            if (!ok) { win.say(r.message); return }
            prompts = [{ id: r.id, title: r.title, summary: r.summary }].concat(prompts)
            win.album = { kind: "songs", title: r.title, subtitle: r.summary, songs: r.songs }
        })
    }
    function search(text) {
        if (!text.trim()) { found = ({}); return }
        core.call("music.search", { accountId: acct, query: text, limit: 30 }, function(ok, r) { if (ok) found = r })
    }
    function playLocal(start, shuffle) {
        core.call("music.local.play", { songs: localSongs, start: start, shuffle: shuffle }, function(ok, r) { if (ok) win.music = r; else win.say(r.message) })
    }
    onSectionChanged: { items = []; total = 0; load(false) }
    Component.onCompleted: load(false)

    FolderDialog {
        id: picker
        title: "A folder of music"
        onAccepted: {
            var f = core.localPath(selectedFolder)
            if (f && localFolders.indexOf(f) < 0) {
                localFolders = localFolders.concat([f])
                core.callNow("settings.set", { key: "local.folders", value: localFolders })
                localSongs = core.scanFolders(localFolders)
            }
        }
    }

    Text { id: heading; text: titleOf(section); color: Theme.text; font.pixelSize: 30; font.weight: Font.Bold }
    Text {
        anchors { left: heading.right; leftMargin: 12; baseline: heading.baseline }
        visible: total > 0; text: total + (section === "songs" ? " songs" : section === "albums" ? " albums" : section === "artists" ? " artists" : "")
        color: Theme.dim; font.pixelSize: 14
    }

    Item {
        anchors { left: parent.left; right: parent.right; top: heading.bottom; bottom: parent.bottom; topMargin: 16 }

        // Songs.
        ListView {
            anchors.fill: parent; clip: true
            visible: section === "songs"
            model: section === "songs" ? items : []
            delegate: SongRow { song: modelData; onPlay: win.playIds(items.slice(Math.max(0, index - 50), index + 450).map(function(s) { return s.id }), modelData.id, false) }
            onAtYEndChanged: if (atYEnd && !loading) load(true)
            ScrollBar.vertical: ScrollBar {}
        }
        // Albums, artists, playlists: a grid of covers.
        GridView {
            id: grid
            anchors.fill: parent; clip: true
            visible: section === "albums" || section === "artists" || section === "playlists"
            model: visible ? items : []
            cellWidth: Math.max(170, width / Math.floor(width / 190)); cellHeight: cellWidth + 50
            delegate: Item {
                width: grid.cellWidth; height: grid.cellHeight
                Poster {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: grid.cellWidth - 18; square: true; item: modelData
                    onClicked: win.album = { kind: section === "albums" ? "album" : section === "artists" ? "artist" : "playlist", id: modelData.id }
                }
            }
            onAtYEndChanged: if (atYEnd && !loading) load(true)
            ScrollBar.vertical: ScrollBar {}
        }
        // Genres.
        Flow {
            anchors.fill: parent; spacing: 10
            visible: section === "genres"
            Repeater {
                model: section === "genres" ? items : []
                Chip { label: modelData.name; onClicked: win.album = { kind: "genre", id: modelData.name, family: modelData.id || "", title: modelData.name } }
            }
        }
        // For You: make a playlist from a sentence, the DJ's playlists, and the mixes.
        Flickable {
            anchors.fill: parent; clip: true
            visible: section === "foryou"
            contentHeight: fy.height + 20
            Column {
                id: fy
                width: parent.width; spacing: 22
                Glass {
                    width: parent.width; height: 120
                    Column {
                        anchors { fill: parent; margins: 16 }
                        spacing: 10
                        Text { text: "Make a playlist"; color: Theme.text; font.pixelSize: 18; font.weight: Font.Bold }
                        Row {
                            spacing: 8; width: parent.width
                            TextField { id: promptField; width: parent.width - 100; placeholderText: "chill 90s hip hop for studying, an hour of upbeat rock with no metal…"; onAccepted: mp.makePlaylist(text) }
                            Button { text: "Make"; onClicked: mp.makePlaylist(promptField.text) }
                        }
                    }
                }
                Column {
                    visible: prompts.length > 0; width: parent.width; spacing: 10
                    Text { text: "Made by the DJ"; color: Theme.text; font.pixelSize: 19; font.weight: Font.Bold }
                    Flow {
                        width: parent.width; spacing: 10
                        Repeater { model: prompts; Chip { label: modelData.title; onClicked: win.album = { kind: "prompt", id: modelData.id, title: modelData.title, subtitle: modelData.summary } } }
                    }
                }
                Text { text: "Made for you"; color: Theme.text; font.pixelSize: 19; font.weight: Font.Bold; visible: mixes.length > 0 }
                Flow {
                    width: parent.width; spacing: 14
                    Repeater {
                        model: mixes
                        Rectangle {
                            width: 190; height: 190; radius: Theme.radius
                            gradient: Gradient { GradientStop { position: 0; color: modelData.c1 ? "#" + modelData.c1.slice(3) : Theme.accent } GradientStop { position: 1; color: modelData.c2 ? "#" + modelData.c2.slice(3) : Theme.accent2 } }
                            Text { anchors { left: parent.left; bottom: parent.bottom; margins: 14 }
                                width: parent.width - 28; text: modelData.title; color: "white"; font.pixelSize: 20; font.weight: Font.Bold; wrapMode: Text.WordWrap }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: win.album = { kind: "mix", id: modelData.id, title: modelData.title, subtitle: modelData.subtitle || "", c1: parent.gradient.stops[0].color, c2: parent.gradient.stops[1].color } }
                        }
                    }
                }
            }
        }
        // On this computer: the folders picked (only those are read).
        Column {
            anchors.fill: parent; spacing: 12
            visible: section === "local"
            Text { width: parent.width; wrapMode: Text.WordWrap; color: Theme.dim; font.pixelSize: 14; text: "Songs from folders you pick. Finstack reads only these folders, nothing else on this computer." }
            Row {
                spacing: 10
                Button { text: "Add a folder…"; onClicked: picker.open() }
                Button { text: "▶  Play all"; enabled: localSongs.length > 0; onClicked: playLocal(0, false) }
                Button { text: "⤮  Shuffle"; enabled: localSongs.length > 0; onClicked: playLocal(0, true) }
            }
            Repeater { model: localFolders; Text { text: "📁  " + modelData; color: Theme.dim; font.pixelSize: 12 } }
            ListView {
                width: parent.width; height: parent.height - 140; clip: true
                model: localSongs
                delegate: SongRow { song: ({ id: "local:" + modelData.id, name: modelData.title, albumArtist: modelData.artist, album: modelData.album }); showCover: false; number: index + 1; onPlay: playLocal(index, false) }
            }
        }
        // Radio: favourite stations and the directory.
        Column {
            anchors.fill: parent; spacing: 12
            visible: section === "radio"
            TextField {
                width: parent.width; placeholderText: "Search internet radio stations"
                onAccepted: core.call("radio.search", { query: text, limit: 60 }, function(ok, r) { if (ok) items = r.stations })
            }
            ListView {
                width: parent.width; height: parent.height - 60; clip: true
                model: section === "radio" ? items : []
                delegate: SongRow {
                    song: ({ id: modelData.id, name: modelData.name, albumArtist: modelData.albumArtist, images: modelData.images })
                    onPlay: core.call("radio.play", { station: modelData }, function(ok, r) { if (ok) win.music = r; else win.say(r.message) })
                }
            }
        }
        // Search.
        Column {
            anchors.fill: parent; spacing: 14
            visible: section === "search"
            TextField { width: parent.width; placeholderText: "Songs, albums and artists"; onTextChanged: searchTimer.restart(); id: searchField }
            Timer { id: searchTimer; interval: 250; onTriggered: mp.search(searchField.text) }
            PosterRow { visible: (found.albums || []).length > 0; title: "Albums"; items: found.albums || []; onPicked: function(i) { win.album = { kind: "album", id: i.id } } }
            PosterRow { visible: (found.artists || []).length > 0; title: "Artists"; items: found.artists || []; onPicked: function(i) { win.album = { kind: "artist", id: i.id } } }
            ListView {
                width: parent.width; height: 400; clip: true
                model: found.songs || []
                delegate: SongRow { song: modelData; onPlay: win.playIds((found.songs || []).map(function(s) { return s.id }), modelData.id, false) }
            }
        }
    }
}
