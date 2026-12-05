import QtQuick
import QtQuick.Controls
import QtQuick.Window

// The window: the backdrop, the sidebar, the page, and the player bar along the bottom (as the Sonicwave desktop
// app has it). Server setup first when there's no server yet.
ApplicationWindow {
    id: win
    width: 1280; height: 820
    minimumWidth: 900; minimumHeight: 600
    visible: true
    title: "Finstack"
    color: Theme.base

    property var accounts: []
    property var libraries: []
    property string page: "media"        // media, foryou, songs, albums, artists, playlists, genres, local, search, settings
    property var album: null             // an album (or mix) opened over the page: {kind, id, title, ...}
    property var music: ({})             // music.state
    property bool playerOpen: false
    property string problem: ""
    readonly property string musicAccount: { for (var i = 0; i < libraries.length; i++) if (libraries[i].tab === "music") return libraries[i].accountId; return accounts.length ? accounts[0].id : "" }
    readonly property string mediaAccount: { for (var i = 0; i < libraries.length; i++) if (libraries[i].tab === "movies_tv") return libraries[i].accountId; return accounts.length ? accounts[0].id : "" }

    function say(text) { problem = text; problemTimer.restart() }
    function refresh() {
        core.call("accounts.list", {}, function(ok, r) {
            if (!ok) return
            accounts = r
            if (r.length === 0) return
            core.call("libraries.list", {}, function(ok2, l) { if (ok2) libraries = l.libraries })
            core.call("music.state", {}, function(ok3, s) { if (ok3) music = s })
        })
    }
    function open(p) { album = null; page = p }
    // Plays songs from a list (ids), starting at one.
    function playIds(ids, startId, shuffle) {
        var p = { accountId: musicAccount, ids: ids, shuffle: !!shuffle }
        if (startId) p.startId = startId
        core.call("music.play", p, function(ok, r) { if (ok) music = r; else say(r.message) })
    }
    function playVideo(item) {
        videoWin.show()
        videoWin.raise()
        core.attachVideo(videoWin)
        core.call("video.open", { accountId: item.accountId || mediaAccount, itemId: item.id, startMs: (item.userData && item.userData.positionMs) || 0 }, function(ok, r) { if (!ok) { say(r.message); videoWin.hide() } })
    }

    Component.onCompleted: refresh()
    Timer { id: problemTimer; interval: 5000; onTriggered: problem = "" }
    Connections {
        target: core
        function onEvent(type, data) {
            if (type === "music.state") music = data
            else if (type === "music.error" && data && data.message) say(data.message)
            else if (type === "video.error" && data && data.message) say(data.message)
            else if (type === "video.state" && data && data.ended) videoWin.hide()
        }
    }

    // The backdrop: the theme's colours, a wash from the top and from the bottom.
    Rectangle {
        id: bg
        anchors.fill: parent
        property var c: Theme.backdrops[Theme.backdrop] || Theme.backdrops.jellyfin
        gradient: Gradient {
            GradientStop { position: 0.0; color: bg.c[0] }
            GradientStop { position: 0.45; color: bg.c[1] }
            GradientStop { position: 1.0; color: bg.c[2] }
        }
    }

    Loader {
        anchors.fill: parent
        active: accounts.length === 0
        sourceComponent: ServerSetup { onDone: refresh() }
    }

    Item {
        anchors.fill: parent
        visible: accounts.length > 0
        Sidebar {
            id: sidebar
            anchors { left: parent.left; top: parent.top; bottom: bar.top; margins: 12 }
            width: 232
        }
        Item {
            anchors { left: sidebar.right; right: parent.right; top: parent.top; bottom: bar.top; margins: 12; leftMargin: 16 }
            clip: true
            Loader {
                anchors.fill: parent
                active: !album
                sourceComponent: page === "media" ? mediaPage : page === "settings" ? settingsPage : musicPage
            }
            Loader {
                anchors.fill: parent
                active: !!album
                sourceComponent: AlbumPage { info: album; onBack: album = null }
            }
        }
        PlayerBar {
            id: bar
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 12; topMargin: 0 }
            height: music && music.song ? 84 : 0
            visible: height > 0
            onOpen: playerOpen = true
        }
        NowPlaying {
            anchors.fill: parent
            visible: playerOpen
            onClose: playerOpen = false
        }
    }
    Component { id: mediaPage; MediaHome {} }
    Component { id: musicPage; MusicPage { section: page } }
    Component { id: settingsPage; Settings {} }

    // A problem, at the top for a few seconds.
    Glass {
        visible: problem !== ""
        high: true
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 16 }
        width: Math.min(560, msg.implicitWidth + 40); height: 44
        Text { id: msg; anchors.centerIn: parent; text: problem; color: Theme.text; font.pixelSize: 14 }
        MouseArea { anchors.fill: parent; onClicked: problem = "" }
    }

    // Films and shows play in their own window, handed to the player.
    Window {
        id: videoWin
        width: 1280; height: 720
        title: "Finstack"
        color: "black"
        onClosing: core.call("video.stop", {}, function() {})
        onWidthChanged: if (visible) core.attachVideo(videoWin)
        onHeightChanged: if (visible) core.attachVideo(videoWin)
        Item {
            anchors.fill: parent
            focus: true
            Keys.onSpacePressed: core.call("video.toggle", {}, function() {})
            Keys.onEscapePressed: { if (videoWin.visibility === Window.FullScreen) videoWin.showNormal(); else videoWin.close() }
            Keys.onPressed: function(e) {
                if (e.key === Qt.Key_F) videoWin.visibility = videoWin.visibility === Window.FullScreen ? Window.Windowed : Window.FullScreen
                else if (e.key === Qt.Key_Right) core.call("video.seek", { offsetMs: 10000 }, function() {})
                else if (e.key === Qt.Key_Left) core.call("video.seek", { offsetMs: -10000 }, function() {})
            }
        }
    }
}
