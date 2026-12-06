import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs

// Songs saved on this computer, from folders you pick: Finstack reads only those folders, nothing else here.
ListView {
    id: lv
    property string query: ""
    property var folders: []
    property var songs: []
    readonly property var shown: {
        var q = query.toLowerCase()
        if (q === "") return songs
        return songs.filter(function(s) { return (s.title + " " + s.artist + " " + s.album).toLowerCase().indexOf(q) >= 0 })
    }
    Component.onCompleted: {
        folders = core.callNow("settings.get", { key: "local.folders", default: [] }) || []
        songs = folders.length ? core.scanFolders(folders) : []
    }
    function play(start, shuffle) {
        core.call("music.local.play", { songs: shown, start: start, shuffle: !!shuffle }, win.musicDone)
    }
    function addFolder(f) {
        if (!f || folders.indexOf(f) >= 0) return
        folders = folders.concat([f])
        core.callNow("settings.set", { key: "local.folders", value: folders })
        songs = core.scanFolders(folders)
    }
    function removeFolder(f) {
        folders = folders.filter(function(x) { return x !== f })
        core.callNow("settings.set", { key: "local.folders", value: folders })
        songs = folders.length ? core.scanFolders(folders) : []
    }
    FolderDialog {
        id: picker
        title: "A folder of music"
        onAccepted: lv.addFolder(core.localPath(selectedFolder))
    }
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    bottomMargin: win.bottomRoom
    model: shown
    ScrollBar.vertical: GlassScrollBar {}
    property real lastY: 0
    onContentYChanged: { win.scrolledBy(contentY - lastY, contentY - originY); lastY = contentY }
    header: Column {
        width: lv.width
        spacing: 10
        bottomPadding: 8
        GlassCard {
            x: 16
            width: parent.width - 32
            height: card.height + 32
            radius: Theme.cardRadius
            Column {
                id: card
                x: 16
                y: 16
                width: parent.width - 32
                spacing: 6
                Row {
                    spacing: 8
                    Icon { name: "computer"; size: 20; color: Theme.accent; anchors.verticalCenter: parent.verticalCenter }
                    Text { text: "Music on this computer"; color: Theme.text; font.pixelSize: Theme.titleMedium; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
                }
                Text {
                    width: parent.width
                    text: "Play the songs saved on this computer alongside your server's. Finstack reads only the folders you pick, nothing else here."
                    color: Theme.dim
                    font.pixelSize: Theme.bodySmall
                    wrapMode: Text.WordWrap
                }
                Repeater {
                    model: lv.folders
                    Item {
                        width: card.width
                        height: 34
                        Icon { id: fi; name: "folder"; size: 18; color: Theme.dim; anchors.verticalCenter: parent.verticalCenter }
                        Text { anchors { left: fi.right; leftMargin: 8; right: rm.left; rightMargin: 8; verticalCenter: parent.verticalCenter } text: modelData; color: Theme.text; font.pixelSize: Theme.bodySmall; elide: Text.ElideMiddle }
                        IconButton { id: rm; anchors { right: parent.right; verticalCenter: parent.verticalCenter } size: 32; iconSize: 18; icon: "close"; color: Theme.dim; onClicked: lv.removeFolder(modelData) }
                    }
                }
                Row {
                    topPadding: 6
                    spacing: 10
                    PillButton { kind: lv.folders.length ? "glass" : "primary"; icon: "add"; text: lv.folders.length ? "Add a folder" : "Add my music"; onClicked: picker.open() }
                    PillButton { visible: lv.songs.length > 0; icon: "play"; text: "Play"; onClicked: lv.play(0, false) }
                    PillButton { visible: lv.songs.length > 0; kind: "glass"; icon: "shuffle"; text: "Shuffle"; onClicked: lv.play(0, true) }
                }
            }
        }
        Text {
            visible: lv.songs.length > 0
            x: 20
            text: Theme.plural(lv.shown.length, "song", "songs")
            color: Theme.dim
            font.pixelSize: Theme.labelMedium
            font.weight: Font.Medium
        }
        Text {
            visible: lv.folders.length > 0 && lv.songs.length === 0
            x: 20
            text: "There are no songs in these folders."
            color: Theme.dim
            font.pixelSize: Theme.bodyLarge
        }
    }
    delegate: SongRow {
        song: ({ id: "local:" + modelData.id, name: modelData.title, albumArtist: modelData.artist, album: modelData.album })
        useLead: true
        lead: String(index + 1)
        showMenu: false
        onPlay: lv.play(index, false)
    }
}
