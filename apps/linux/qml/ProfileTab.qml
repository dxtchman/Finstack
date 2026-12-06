import QtQuick
import QtQuick.Controls
import Qt5Compat.GraphicalEffects

// Profile: your servers and accounts, the look (Glass) and its backdrop (it changes as you pick), what the DJ
// calls you, and about Finstack. Films' and music's own settings are on their tabs, under the gear.
Flickable {
    id: pf
    contentHeight: col.height + win.bottomRoom
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: GlassScrollBar {}
    property real lastY: 0
    onContentYChanged: { win.scrolledBy(contentY - lastY, contentY); lastY = contentY }
    property var about: core.callNow("core.info", {}) || ({})
    property var themes: core.callNow("themes.list", {}) || []
    readonly property var glass: { for (var i = 0; i < themes.length; i++) if (themes[i].id === "glass") return themes[i]; return { name: "Glass", tagline: "" } }
    property string name: core.callNow("settings.get", { key: "profile.name", default: "" }) || ""

    Column {
        id: col
        x: 20
        width: Math.min(860, pf.width - 40)
        spacing: 12
        topPadding: 4

        SectionTitle { text: "Servers" }
        Repeater {
            model: win.accounts
            GlassCard {
                width: col.width
                height: 82
                radius: Theme.cardRadius
                Icon { id: serverIcon; x: 18; anchors.verticalCenter: parent.verticalCenter; name: "server"; size: 26; color: Theme.dim }
                Column {
                    anchors { left: serverIcon.right; leftMargin: 16; right: signOut.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    Text { width: parent.width; text: modelData.server ? modelData.server.name || "" : ""; color: Theme.text; font.pixelSize: Theme.titleMedium; font.weight: Font.DemiBold; elide: Text.ElideRight }
                    Text {
                        width: parent.width
                        text: [modelData.userName || "", modelData.server ? [modelData.server.kindName || modelData.server.kind || "", modelData.server.version || ""].join(" ").trim() : ""].filter(function(s) { return s !== "" }).join("  ·  ")
                        color: Theme.dim
                        font.pixelSize: Theme.bodySmall
                        elide: Text.ElideRight
                    }
                    Text { width: parent.width; text: modelData.server ? modelData.server.url || "" : ""; color: Theme.dim; font.pixelSize: Theme.bodySmall; elide: Text.ElideRight }
                }
                PillButton {
                    id: signOut
                    anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
                    kind: "glass"
                    icon: "logout"
                    text: "Sign out"
                    pad: 16
                    onClicked: { confirm.account = modelData; confirm.open() }
                }
            }
        }
        PillButton { icon: "add"; text: "Add a server"; onClicked: win.open("addserver", {}) }

        SectionTitle { text: "Look" }
        GlassCard {
            width: col.width
            height: 74
            radius: Theme.cardRadius
            lens: false
            Item {
                id: preview
                x: 14
                anchors.verticalCenter: parent.verticalCenter
                width: 72
                height: 48
                layer.enabled: true
                layer.effect: OpacityMask { maskSource: Rectangle { width: 72; height: 48; radius: 10 } }
                Backdrop { anchors.fill: parent }
                Rectangle { x: 7; y: 7; width: 32; height: 18; radius: 6; color: Qt.rgba(1, 1, 1, 0.16); border.color: Qt.rgba(1, 1, 1, 0.4); border.width: 1 }
                Rectangle { anchors { right: parent.right; bottom: parent.bottom; margins: 7 } width: 14; height: 14; radius: 7; color: Theme.accent }
            }
            Column {
                anchors { left: preview.right; leftMargin: 14; right: inUse.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                Text { text: pf.glass.name || "Glass"; color: Theme.text; font.pixelSize: Theme.titleSmall; font.weight: Font.DemiBold }
                Text { width: parent.width; text: pf.glass.tagline || "Clear glass over your backdrop, after Apple's Liquid Glass"; color: Theme.dim; font.pixelSize: Theme.bodySmall; elide: Text.ElideRight }
            }
            Text { id: inUse; anchors { right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter } text: "In use"; color: Theme.accent; font.pixelSize: Theme.labelSmall; font.weight: Font.Medium }
        }
        // The backdrop under everything; it changes as you pick.
        SettingsCard {
            title: "Backdrop"
            Flow {
                width: parent ? parent.width : 600
                spacing: 12
                topPadding: 8
                bottomPadding: 12
                Repeater {
                    model: Theme.backdrops
                    Item {
                        id: tile
                        readonly property bool chosen: Theme.backdrop === modelData.id
                        width: 132
                        height: 84 + 26
                        Item {
                            id: swatch
                            width: 132
                            height: 84
                            Rectangle {
                                anchors.fill: parent
                                anchors.margins: -3
                                radius: 19
                                color: "transparent"
                                border.width: 2
                                border.color: tile.chosen ? Theme.accent : (tp.containsMouse ? Qt.rgba(1, 1, 1, 0.3) : "transparent")
                            }
                            Item {
                                anchors.fill: parent
                                layer.enabled: true
                                layer.effect: OpacityMask { maskSource: Rectangle { width: 132; height: 84; radius: 16 } }
                                Backdrop { anchors.fill: parent; kind: modelData.id; cover: modelData.id === "nowplaying" ? Theme.image(win.music ? win.music.song : null) : "" }
                                Icon { visible: modelData.id === "nowplaying"; anchors.centerIn: parent; name: "music"; size: 26; color: Qt.rgba(1, 1, 1, 0.5) }
                            }
                            Edge { anchors.fill: parent; radius: 16; strength: 0.6 }
                            Rectangle {
                                visible: tile.chosen
                                anchors { right: parent.right; top: parent.top; margins: 8 }
                                width: 22
                                height: 22
                                radius: 11
                                color: Theme.accent
                                Icon { anchors.centerIn: parent; name: "check"; size: 14; color: Theme.accentInk }
                            }
                        }
                        Text {
                            anchors { top: swatch.bottom; topMargin: 6; horizontalCenter: swatch.horizontalCenter }
                            text: modelData.name
                            color: tile.chosen ? Theme.text : Theme.dim
                            font.pixelSize: Theme.bodySmall
                            font.weight: tile.chosen ? Font.DemiBold : Font.Normal
                        }
                        Press { id: tp; target: swatch; hoverScale: 1.03; pressScale: 0.95; onClicked: win.setBackdrop(modelData.id) }
                    }
                }
            }
        }
        SettingsCard {
            title: "What Finstack calls you"
            detail: "The DJ greets you by it."
            GlassField {
                width: Math.min(parent ? parent.width : 400, 420)
                placeholderText: "Your name"
                text: pf.name
                onEditingFinished: core.call("settings.set", { key: "profile.name", value: text.trim() }, function() {})
            }
            Item { width: 1; height: 12 }
        }
        Text {
            width: col.width
            text: "Settings for films and shows, and for music, are on the Media and Music tabs (the gear by Refresh)."
            color: Theme.dim
            font.pixelSize: Theme.bodySmall
            wrapMode: Text.WordWrap
        }
        SectionTitle { text: "About" }
        Text {
            width: col.width
            text: "Finstack " + (pf.about.version || "") + (pf.about.audioEngine ? "\n" + pf.about.audioEngine + "  ·  SQLite " + (pf.about.sqlite || "") : "") + (pf.about.deviceName ? "\nThis computer: " + pf.about.deviceName : "")
            color: Theme.dim
            font.pixelSize: Theme.bodySmall
            lineHeight: 1.3
            wrapMode: Text.WordWrap
        }
    }
    GlassDialog {
        id: confirm
        parent: win.contentItem
        property var account: null
        title: "Sign out of " + (account && account.server ? account.server.name : "this server") + "?"
        text: "Finstack forgets this sign-in and what it saved from the server. You can sign in again any time."
        buttons: [
            PillButton { text: "Sign out"; onClicked: { var a = confirm.account; confirm.close(); core.call("accounts.remove", { accountId: a.id }, function() { win.refresh() }) } },
            PillButton { kind: "text"; text: "Cancel"; onClicked: confirm.close() }
        ]
    }
}
