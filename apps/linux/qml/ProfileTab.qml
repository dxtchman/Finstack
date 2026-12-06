import QtQuick
import QtQuick.Controls
import Qt5Compat.GraphicalEffects

// Profile: your servers and accounts, the look (Glass) and its backdrop (it changes as you pick), what the DJ
// calls you, and about Firefin. Films' and music's own settings are on their tabs, under the gear.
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

        SectionTitle { text: "Theme" }
        Repeater {
            model: pf.themes
            Rectangle {
                id: themeRow
                readonly property var doc: core.callNow("themes.get", { id: modelData.id }) || ({})
                readonly property var c: doc.colors || ({})
                readonly property var g: doc.gradients || ({})
                readonly property bool chosen: modelData.id === "glass"
                width: col.width
                height: 68
                radius: 14
                color: Theme.alpha(Theme.surface, themePress.containsMouse ? 0.95 : 0.8)
                border.width: chosen ? 2 : 0
                border.color: Theme.accent
                // A tiny preview: the theme's background, a card, and its accent.
                Item {
                    id: preview
                    x: 12
                    anchors.verticalCenter: parent.verticalCenter
                    width: 64
                    height: 44
                    layer.enabled: true
                    layer.effect: OpacityMask { maskSource: Rectangle { width: 64; height: 44; radius: 8 } }
                    Rectangle {
                        anchors.fill: parent
                        color: themeRow.c.background || "#000000"
                        gradient: themeRow.g.background ? backdropGradient : undefined
                        Gradient {
                            id: backdropGradient
                            GradientStop { position: 0; color: themeRow.g.background ? themeRow.g.background.colors[0] : "#000000" }
                            GradientStop { position: 1; color: themeRow.g.background ? themeRow.g.background.colors[themeRow.g.background.colors.length - 1] : "#000000" }
                        }
                    }
                    Rectangle {
                        x: 6
                        y: 6
                        width: 30
                        height: 18
                        radius: Math.min(6, (themeRow.doc.shape || {}).cardRadius || 0)
                        color: themeRow.c.surfaceHigh || "#333333"
                    }
                    Rectangle {
                        anchors { right: parent.right; bottom: parent.bottom; margins: 6 }
                        width: 14
                        height: 14
                        radius: 7
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0; color: themeRow.g.accent ? themeRow.g.accent.colors[0] : (themeRow.c.accent || "#ffffff") }
                            GradientStop { position: 1; color: themeRow.g.accent ? themeRow.g.accent.colors[themeRow.g.accent.colors.length - 1] : (themeRow.c.accent || "#ffffff") }
                        }
                    }
                }
                Column {
                    anchors { left: preview.right; leftMargin: 14; right: inUse.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    Text { text: modelData.name || ""; color: Theme.text; font.pixelSize: Theme.titleSmall; font.weight: Font.DemiBold }
                    Text { width: parent.width; text: modelData.tagline || ""; color: Theme.dim; font.pixelSize: Theme.bodySmall; elide: Text.ElideRight }
                }
                Text { id: inUse; visible: themeRow.chosen; anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter } text: "In use"; color: Theme.accent; font.pixelSize: Theme.labelSmall; font.weight: Font.Medium }
                Press {
                    id: themePress
                    target: null
                    onClicked: if (!themeRow.chosen) win.say("This computer has the Glass look; " + (modelData.name || "that theme") + " is on the phone.")
                }
            }
        }
        // The backdrop under everything; it changes as you pick.
        SettingsCard {
            title: "Backdrop"
            Flow {
                id: tiles
                width: parent ? parent.width : 600
                readonly property int across: width >= 6 * 104 + 60 ? 6 : 3
                readonly property real tileW: Math.floor((width - (across - 1) * 12) / across)
                spacing: 12
                topPadding: 8
                bottomPadding: 12
                Repeater {
                    model: Theme.backdrops
                    // A glass tile with a small live copy of the backdrop; the chosen one is the lens, with a tick.
                    Item {
                        id: tile
                        readonly property bool chosen: Theme.backdrop === modelData.id
                        width: tiles.tileW
                        height: swatch.height + 12 + 28
                        GlassCard { anchors.fill: parent; radius: 20; lens: tile.chosen; hovered: tp.containsMouse }
                        Item {
                            id: swatch
                            x: 6
                            y: 6
                            width: tile.width - 12
                            height: Math.round(width * 0.62)
                            Item {
                                anchors.fill: parent
                                layer.enabled: true
                                layer.effect: OpacityMask { maskSource: Rectangle { width: swatch.width; height: swatch.height; radius: 14 } }
                                Backdrop { anchors.fill: parent; kind: modelData.id; cover: modelData.id === "nowplaying" ? Theme.image(win.music ? win.music.song : null) : "" }
                                Icon { visible: modelData.id === "nowplaying"; anchors.centerIn: parent; name: "music"; size: 26; color: Qt.rgba(1, 1, 1, 0.5) }
                            }
                            Edge { anchors.fill: parent; radius: 14; strength: 0.6 }
                            Rectangle {
                                visible: tile.chosen
                                anchors { right: parent.right; top: parent.top; margins: 7 }
                                width: 22
                                height: 22
                                radius: 11
                                color: Theme.accent
                                Icon { anchors.centerIn: parent; name: "check"; size: 14; color: Theme.accentInk }
                            }
                        }
                        Text {
                            anchors { top: swatch.bottom; topMargin: 7; horizontalCenter: parent.horizontalCenter }
                            width: parent.width - 12
                            horizontalAlignment: Text.AlignHCenter
                            text: modelData.name
                            color: tile.chosen ? Theme.text : Theme.dim
                            font.pixelSize: Theme.bodySmall
                            font.weight: tile.chosen ? Font.DemiBold : Font.Normal
                            elide: Text.ElideRight
                        }
                        Press { id: tp; hoverScale: 1.03; pressScale: 0.95; onClicked: win.setBackdrop(modelData.id) }
                    }
                }
            }
        }
        SettingsCard {
            title: "What Firefin calls you"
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
            text: "Firefin " + (pf.about.version || "") + (pf.about.audioEngine ? "\n" + pf.about.audioEngine + "  ·  SQLite " + (pf.about.sqlite || "") : "") + (pf.about.deviceName ? "\nThis computer: " + pf.about.deviceName : "")
            color: Theme.dim
            font.pixelSize: Theme.bodySmall
            lineHeight: 1.3
            wrapMode: Text.WordWrap
        }
        PillButton {
            icon: "arrowDown"
            text: "Check for updates"
            onClicked: Qt.openUrlExternally("https://github.com/dxtchman/Finstack/releases/tag/android-preview")
        }
    }
    GlassDialog {
        id: confirm
        property var account: null
        title: "Sign out of " + (account && account.server ? account.server.name : "this server") + "?"
        text: "Firefin forgets this sign-in and what it saved from the server. You can sign in again any time."
        buttons: [
            PillButton { text: "Sign out"; onClicked: { var a = confirm.account; confirm.close(); core.call("accounts.remove", { accountId: a.id }, function() { win.refresh() }) } },
            PillButton { kind: "text"; text: "Cancel"; onClicked: confirm.close() }
        ]
    }
}
