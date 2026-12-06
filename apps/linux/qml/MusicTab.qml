import QtQuick

// The Music tab: the search box, the sections (For You, Songs, Albums, Artists, Playlists, Genres, Local, Radio),
// a line while the library is being copied, and the section. The first time, the library is copied from the server;
// after that, Refresh catches up.
Item {
    id: tab
    // The section: the start option's, else the one you were on last time.
    property string section: win.dev.tab === "music" && win.dev.section ? win.dev.section : (known(win.place.musicSection) ? win.place.musicSection : "foryou")
    function known(id) { for (var i = 0; i < sections.length; i++) if (sections[i][0] === id) return true; return false }
    onSectionChanged: win.musicSection = section
    readonly property string query: search.text.trim()
    property string debounced: ""
    onQueryChanged: queryTimer.restart()
    Timer { id: queryTimer; interval: 300; onTriggered: tab.debounced = tab.query }
    readonly property var sections: [["foryou", "For You"], ["songs", "Songs"], ["albums", "Albums"], ["artists", "Artists"],
        ["playlists", "Playlists"], ["genres", "Genres"], ["local", "Local"], ["radio", "Radio"]]
    Connections { target: win; function onFindRequested() { if (tab.visible) search.focusSearch() } }
    // The first time, the library is copied here; after that, Refresh does it.
    readonly property string account: win.musicAccount
    property bool started: false
    onAccountChanged: start()
    Component.onCompleted: { win.musicSection = section; start() }
    function start() {
        if (!account || started) return
        started = true
        core.call("music.state", {}, win.musicDone)
        win.loadMusicStatus(function(s) {
            if (s && (!s.libraries || s.libraries.length === 0)) win.syncMusic(false)
        })
    }

    Text {
        visible: !win.musicAccount
        x: 20
        y: 12
        text: "There's no music library on your servers."
        color: Theme.dim
        font.pixelSize: Theme.bodyLarge
    }
    SearchField {
        id: search
        visible: !!win.musicAccount
        x: 16
        y: 4
        width: parent.width - 32
        placeholder: "Search your music"
    }
    ChipRow {
        id: chips
        visible: !!win.musicAccount
        anchors { left: parent.left; right: parent.right; top: search.bottom; topMargin: 10 }
        height: 36
        model: tab.sections
        current: { for (var i = 0; i < tab.sections.length; i++) if (tab.sections[i][0] === tab.section) return i; return 0 }
        delegate: Chip {
            anchors.verticalCenter: parent ? parent.verticalCenter : undefined
            label: modelData[1]
            selected: modelData[0] === tab.section
            onClicked: tab.section = modelData[0]
        }
    }
    // Copying the library, or why it couldn't be.
    Column {
        id: notes
        visible: !!win.musicAccount
        anchors { left: parent.left; right: parent.right; top: chips.bottom; topMargin: 8 }
        GlassCard {
            visible: !!win.musicSync
            x: 16
            width: parent.width - 32
            height: visible ? 46 : 0
            radius: 14
            Row {
                x: 14
                anchors.verticalCenter: parent.verticalCenter
                spacing: 12
                Spinner { size: 18; anchors.verticalCenter: parent.verticalCenter }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: win.musicSync && win.musicSync.total > 0 ? "Copying your music library: " + Theme.count(win.musicSync.done) + " of " + Theme.count(win.musicSync.total) : "Copying your music library"
                    color: Theme.text
                    font.pixelSize: Theme.bodyMedium
                }
            }
        }
        GlassCard {
            visible: win.musicSyncError !== "" && !win.musicSync
            x: 16
            width: parent.width - 32
            height: visible ? errCol.height + 20 : 0
            radius: 14
            Column {
                id: errCol
                x: 14
                y: 10
                width: parent.width - 28
                spacing: 4
                Text { text: "Your music library couldn't be copied here"; color: Theme.text; font.pixelSize: Theme.titleSmall; font.weight: Font.DemiBold }
                Text { width: parent.width; text: win.musicSyncError; color: Theme.dim; font.pixelSize: Theme.bodySmall; wrapMode: Text.WordWrap }
                PillButton { kind: "text"; pad: 8; text: "Try again"; onClicked: win.syncMusic(false) }
            }
        }
    }
    Item {
        id: body
        visible: !!win.musicAccount
        anchors { left: parent.left; right: parent.right; top: notes.bottom; topMargin: notes.height > 0 ? 8 : 2; bottom: parent.bottom }
        clip: true
        Section { chosen: tab.section === "foryou"; sourceComponent: ForYou {} }
        Section { chosen: tab.section === "songs"; sourceComponent: MusicSongs { query: tab.debounced } }
        Section { chosen: tab.section === "albums"; sourceComponent: MusicGrid { kind: "albums"; query: tab.debounced } }
        Section { chosen: tab.section === "artists"; sourceComponent: MusicGrid { kind: "artists"; query: tab.debounced } }
        Section { chosen: tab.section === "playlists"; sourceComponent: MusicPlaylists { query: tab.debounced } }
        Section { chosen: tab.section === "genres"; sourceComponent: MusicGenres { query: tab.debounced } }
        Section { chosen: tab.section === "local"; sourceComponent: MusicLocal { query: tab.debounced } }
        Section { chosen: tab.section === "radio"; sourceComponent: MusicRadio { query: tab.debounced } }
    }
}
