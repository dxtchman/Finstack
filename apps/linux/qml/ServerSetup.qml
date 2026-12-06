import QtQuick
import QtQuick.Dialogs

// Setting up: your server (Jellyfin, Emby or Plex), signing in (a password, or a code with Quick Connect and Plex),
// then, only if you want, folders of music on this computer. Finstack reads nothing else here: no access to all your
// files, only the folders you pick.
Item {
    id: setup
    property bool canCancel: false
    signal done()
    signal cancel()
    property int step: 0          // 0 the server and signing in, 1 music on this computer
    property var server: null
    property bool busy: false
    property string error: ""
    property bool quickConnect: false
    property var request: null     // {code, secret, server} while a code is showing
    property var folders: []
    readonly property bool plex: !!server && server.kind === "plex"

    function find() {
        if (address.text.trim() === "" || busy) return
        busy = true; error = ""; server = null; request = null; quickConnect = false
        core.call("server.discover", { address: address.text.trim() }, function(ok, r) {
            busy = false
            if (!ok) { error = r.message; return }
            server = r
            if (r.supported !== false) core.call("auth.quickConnect.available", { server: r }, function(ok2, q) { setup.quickConnect = ok2 && !!q.available })
            if (r.kind !== "plex") Qt.callLater(function() { user.forceActiveFocus() })
        })
    }
    function signIn() {
        if (!server || busy || user.text.trim() === "") return
        busy = true; error = ""
        core.call("auth.signIn", { server: server, username: user.text.trim(), password: pass.text }, function(ok, r) {
            busy = false
            if (ok) signedIn(); else error = r.message
        })
    }
    function startCode() {
        if (!server || busy) return
        busy = true; error = ""
        core.call("auth.quickConnect.start", { server: server }, function(ok, r) {
            busy = false
            if (ok) request = r; else error = r.message
        })
    }
    function signedIn() {
        request = null
        if (canCancel) { setup.done(); return }
        step = 1
    }
    function finish() { core.call("settings.set", { key: "local.folders", value: folders }, function() { setup.done() }) }
    // While a code is showing, check every few seconds whether it was approved.
    Timer {
        interval: 3000
        repeat: true
        running: !!setup.request
        onTriggered: core.call("auth.quickConnect.check", { server: setup.request.server || setup.server, secret: setup.request.secret }, function(ok, r) {
            if (!setup.request) return
            if (!ok) { setup.error = r.message; setup.request = null; return }
            if (r.approved) setup.signedIn()
        })
    }
    FolderDialog {
        id: picker
        title: "A folder of music"
        onAccepted: {
            var f = core.localPath(selectedFolder)
            if (f && setup.folders.indexOf(f) < 0) setup.folders = setup.folders.concat([f])
        }
    }

    Flickable {
        anchors.fill: parent
        contentHeight: Math.max(height, card.height + 80)
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        GlassCard {
            id: card
            anchors.horizontalCenter: parent.horizontalCenter
            y: Math.max(40, (parent.height - height) / 2)
            width: Math.min(500, setup.width - 48)
            height: col.height + 64
            radius: 30
            Column {
                id: col
                x: 32
                y: 32
                width: parent.width - 64
                spacing: 14
                Text {
                    text: setup.step === 1 ? "Music on this computer" : setup.canCancel ? "Add a server" : "Welcome to Finstack"
                    color: Theme.text
                    font.pixelSize: 30
                    font.weight: Font.Bold
                    font.letterSpacing: -0.5
                }
                Text {
                    width: parent.width
                    wrapMode: Text.WordWrap
                    color: Theme.dim
                    font.pixelSize: Theme.bodyMedium
                    text: setup.step === 1 ? "Finstack can also play the songs saved on this computer, in the Local section of Music. Pick the folders they're in: Finstack reads only those, nothing else here."
                        : "Your films, shows and music from your own server, in one place. Where is it?"
                }
                // The server.
                Row {
                    visible: setup.step === 0
                    width: parent.width
                    spacing: 8
                    GlassField { id: address; width: parent.width - findButton.width - 8; placeholderText: "192.168.1.20 or media.example.com"; onAccepted: setup.find() }
                    PillButton { id: findButton; height: 44; text: "Find server"; busy: setup.busy && !setup.server; enabled: address.text.trim() !== ""; onClicked: setup.find() }
                }
                GlassCard {
                    visible: setup.step === 0 && !!setup.server
                    width: parent.width
                    height: visible ? serverCol.height + 28 : 0
                    radius: 18
                    Icon { id: dns; x: 16; y: 16; name: "server"; size: 24; color: Theme.accent }
                    Column {
                        id: serverCol
                        anchors { left: dns.right; leftMargin: 14; right: parent.right; rightMargin: 16 }
                        y: 14
                        Text { width: parent.width; text: setup.server ? setup.server.name || "" : ""; color: Theme.text; font.pixelSize: Theme.titleMedium; font.weight: Font.DemiBold; elide: Text.ElideRight }
                        Text { width: parent.width; text: setup.server ? ((setup.server.kindName || "") + " " + (setup.server.version || "")).trim() + "  ·  " + (setup.server.url || "") : ""; color: Theme.dim; font.pixelSize: Theme.bodySmall; elide: Text.ElideRight }
                        Text { visible: !!setup.server && setup.server.supported === false && !!setup.server.note; width: parent.width; topPadding: 6; text: setup.server ? setup.server.note || "" : ""; color: Theme.text; font.pixelSize: Theme.bodyMedium; wrapMode: Text.WordWrap }
                    }
                }
                // A code to approve (Quick Connect), or to type at plex.tv/link.
                GlassCard {
                    visible: setup.step === 0 && !!setup.request
                    width: parent.width
                    height: visible ? codeCol.height + 40 : 0
                    radius: 18
                    Column {
                        id: codeCol
                        x: 20
                        y: 20
                        width: parent.width - 40
                        spacing: 10
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: setup.plex ? "Your Plex code" : "Quick Connect code"; color: Theme.dim; font.pixelSize: Theme.titleSmall }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: !setup.request ? "" : setup.plex ? setup.request.code : String(setup.request.code).replace(/(.{3})(?=.)/g, "$1 ")
                            color: Theme.accent
                            font.pixelSize: 44
                            font.weight: Font.Bold
                            font.letterSpacing: 4
                        }
                        Text {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.WordWrap
                            text: setup.plex ? "Go to plex.tv/link on any device where you're signed in to Plex, and enter this code."
                                : "On a phone, TV or browser that's already signed in, open your profile, choose Quick Connect and enter this code."
                            color: Theme.text
                            font.pixelSize: Theme.bodyMedium
                        }
                        Row {
                            anchors.horizontalCenter: parent.horizontalCenter
                            spacing: 10
                            Spinner { size: 18; anchors.verticalCenter: parent.verticalCenter }
                            Text { text: "Waiting for approval"; color: Theme.dim; font.pixelSize: Theme.bodySmall; anchors.verticalCenter: parent.verticalCenter }
                        }
                        PillButton { anchors.horizontalCenter: parent.horizontalCenter; kind: "text"; text: setup.plex ? "Cancel" : "Use a password instead"; onClicked: setup.request = null }
                    }
                }
                Text {
                    visible: setup.step === 0 && setup.plex && !setup.request && setup.server.supported !== false
                    width: parent.width
                    wrapMode: Text.WordWrap
                    text: "Plex signs in with a code: you type it at plex.tv/link, where you're signed in to Plex."
                    color: Theme.dim
                    font.pixelSize: Theme.bodyMedium
                }
                PillButton { visible: setup.step === 0 && setup.plex && !setup.request && setup.server.supported !== false; text: "Sign in with a code"; busy: setup.busy; onClicked: setup.startCode() }
                // Signing in with a password.
                Column {
                    visible: setup.step === 0 && !!setup.server && !setup.plex && !setup.request && setup.server.supported !== false
                    width: parent.width
                    spacing: 10
                    GlassField { id: user; width: parent.width; placeholderText: "Username"; onAccepted: pass.forceActiveFocus() }
                    GlassField { id: pass; width: parent.width; placeholderText: "Password"; echoMode: TextInput.Password; onAccepted: setup.signIn() }
                    Row {
                        spacing: 10
                        PillButton { text: "Sign in"; busy: setup.busy; enabled: user.text.trim() !== ""; onClicked: setup.signIn() }
                        PillButton { visible: setup.quickConnect; kind: "glass"; text: "Use Quick Connect"; onClicked: setup.startCode() }
                    }
                }
                // Music on this computer (only the folders picked are read).
                Column {
                    visible: setup.step === 1
                    width: parent.width
                    spacing: 6
                    Repeater {
                        model: setup.folders
                        Row {
                            spacing: 8
                            Icon { name: "folder"; size: 18; color: Theme.dim; anchors.verticalCenter: parent.verticalCenter }
                            Text { text: modelData; color: Theme.text; font.pixelSize: Theme.bodySmall; elide: Text.ElideMiddle; width: col.width - 30; anchors.verticalCenter: parent.verticalCenter }
                        }
                    }
                    PillButton { kind: "glass"; icon: "add"; text: "Add a folder"; onClicked: picker.open() }
                }
                Text { visible: setup.error !== ""; width: parent.width; text: setup.error; color: Theme.error; font.pixelSize: Theme.bodyMedium; wrapMode: Text.WordWrap }
                Row {
                    anchors.right: parent.right
                    spacing: 10
                    PillButton { visible: setup.step === 0 && setup.canCancel; kind: "text"; text: "Cancel"; onClicked: setup.cancel() }
                    PillButton { visible: setup.step === 1 && setup.folders.length === 0; kind: "text"; text: "Not now"; onClicked: setup.finish() }
                    PillButton { visible: setup.step === 1 && setup.folders.length > 0; text: "Done"; onClicked: setup.finish() }
                }
            }
        }
    }
}
