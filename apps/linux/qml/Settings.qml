import QtQuick
import QtQuick.Controls

// Settings: your name (the DJ uses it), the backdrop, the DJ's mood, Automix, servers.
Flickable {
    contentHeight: col.height + 40
    clip: true
    property var s: core.callNow("music.settings.get", {})
    Column {
        id: col
        width: Math.min(parent.width, 720)
        spacing: 18
        Text { text: "Settings"; color: Theme.text; font.pixelSize: 30; font.weight: Font.Bold }
        Glass {
            width: parent.width; height: c1.implicitHeight + 32
            Column {
                id: c1; anchors { left: parent.left; right: parent.right; top: parent.top; margins: 16 }
                    spacing: 10
                Text { text: "What Finstack calls you"; color: Theme.text; font.pixelSize: 16; font.weight: Font.DemiBold }
                TextField {
                    width: parent.width; placeholderText: "Your name"
                    text: core.callNow("settings.get", { key: "profile.name", default: "" }) || ""
                    onEditingFinished: core.callNow("settings.set", { key: "profile.name", value: text.trim() })
                }
                Text { text: "Backdrop"; color: Theme.text; font.pixelSize: 16; font.weight: Font.DemiBold; topPadding: 6 }
                Flow {
                    width: parent.width; spacing: 8
                    Repeater { model: ["jellyfin", "midnight", "aurora", "sunset", "ocean"]; Chip { label: modelData.charAt(0).toUpperCase() + modelData.slice(1); selected: Theme.backdrop === modelData; onClicked: Theme.backdrop = modelData } }
                }
            }
        }
        Glass {
            width: parent.width; height: c2.implicitHeight + 32
            Column {
                id: c2; anchors { left: parent.left; right: parent.right; top: parent.top; margins: 16 }
                    spacing: 10
                Text { text: "Music"; color: Theme.text; font.pixelSize: 16; font.weight: Font.DemiBold }
                CheckBox { text: "Automix: blend every song into the next"; checked: s.automix; onToggled: core.callNow("music.settings.set", { automix: checked }) }
                CheckBox { text: "Shuffles put songs that mix side by side"; checked: s.automixOrder; onToggled: core.callNow("music.settings.set", { automixOrder: checked }) }
                Text { text: "The DJ's mood"; color: Theme.dim; font.pixelSize: 13 }
                Flow {
                    width: parent.width; spacing: 8
                    Repeater {
                        model: [["normal", "Normal"], ["hype", "Hype"], ["chill", "Chill"], ["sassy", "Sassy"], ["angry", "Angry"], ["sad", "Sad"], ["funny", "Funny"]]
                        Chip { label: modelData[1]; selected: (s.djMood || "normal") === modelData[0]; onClicked: { core.callNow("music.settings.set", { djMood: modelData[0] }); s = core.callNow("music.settings.get", {}) } }
                    }
                }
            }
        }
        Glass {
            width: parent.width; height: c3.implicitHeight + 32
            Column {
                id: c3; anchors { left: parent.left; right: parent.right; top: parent.top; margins: 16 }
                    spacing: 10
                Text { text: "Servers"; color: Theme.text; font.pixelSize: 16; font.weight: Font.DemiBold }
                Repeater {
                    model: win.accounts
                    Row {
                        spacing: 12
                        Text { text: (modelData.server ? modelData.server.name : "") + "  ·  " + (modelData.userName || ""); color: Theme.text; font.pixelSize: 14; anchors.verticalCenter: parent.verticalCenter }
                        Button { text: "Sign out"; flat: true; onClicked: core.call("accounts.remove", { accountId: modelData.id }, function() { win.refresh() }) }
                    }
                }
            }
        }
    }
}
