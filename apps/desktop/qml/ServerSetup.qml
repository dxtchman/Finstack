import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs

// Setting up: your server (Jellyfin, Emby or Plex), signing in, then, only if you want, folders of music on this
// computer. Finstack reads nothing else here: no access to all your files, only the folders you pick.
Item {
    id: setup
    signal done()
    property int step: 0          // 0 the server, 1 signing in, 2 music on this computer
    property var server: null
    property bool busy: false
    property string error: ""
    property var folders: []

    function discover() {
        busy = true; error = ""
        core.call("server.discover", { address: address.text.trim() }, function(ok, r) {
            busy = false
            if (ok) { server = r; step = 1 } else error = r.message
        })
    }
    function signIn() {
        busy = true; error = ""
        core.call("auth.signIn", { server: server, username: user.text.trim(), password: pass.text }, function(ok, r) {
            busy = false
            if (ok) step = 2; else error = r.message
        })
    }
    function finish() {
        core.call("settings.set", { key: "local.folders", value: folders }, function() { setup.done() })
    }

    FolderDialog {
        id: picker
        title: "A folder of music"
        onAccepted: {
            var f = core.localPath(selectedFolder)
            if (f && folders.indexOf(f) < 0) folders = folders.concat([f])
        }
    }

    Glass {
        anchors.centerIn: parent
        width: 460; height: col.implicitHeight + 56
        Column {
            id: col
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 28 }
            spacing: 14
            Text { text: step === 2 ? "Music on this computer" : "Welcome to Finstack"; color: Theme.text; font.pixelSize: 28; font.weight: Font.Bold }
            Text {
                width: parent.width; wrapMode: Text.WordWrap; color: Theme.dim; font.pixelSize: 14
                text: step === 0 ? "Your films, shows and music from your own server. Where is it?"
                    : step === 1 ? "Sign in to " + (server ? server.name : "your server") + "."
                    : "Want to add songs saved on this computer too? Pick the folders they're in. Finstack only reads the folders you pick."
            }
            TextField {
                id: address; visible: step === 0; width: parent.width
                placeholderText: "Server address (192.168.1.20 or https://media.example.com)"
                onAccepted: discover()
            }
            TextField { id: user; visible: step === 1; width: parent.width; placeholderText: "Username" }
            TextField { id: pass; visible: step === 1; width: parent.width; placeholderText: "Password"; echoMode: TextInput.Password; onAccepted: signIn() }
            Column {
                visible: step === 2; width: parent.width; spacing: 6
                Repeater {
                    model: folders
                    Text { text: "📁  " + modelData; color: Theme.text; font.pixelSize: 13; elide: Text.ElideMiddle; width: parent.width }
                }
                Button { text: "Add a folder…"; onClicked: picker.open() }
            }
            Text { visible: error !== ""; text: error; color: "#ff7a7a"; width: parent.width; wrapMode: Text.WordWrap }
            Row {
                spacing: 10
                layoutDirection: Qt.RightToLeft
                width: parent.width
                Button {
                    text: busy ? "…" : step === 2 ? (folders.length ? "Done" : "Not now") : "Next"
                    enabled: !busy && (step !== 0 || address.text.trim() !== "") && (step !== 1 || user.text.trim() !== "")
                    onClicked: step === 0 ? discover() : step === 1 ? signIn() : finish()
                }
                Button { visible: step === 1; text: "Back"; flat: true; onClicked: step = 0 }
            }
        }
    }
}
