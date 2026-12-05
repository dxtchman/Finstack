import QtQuick
import QtQuick.Controls

// The sidebar: the DJ up top, then Media, Music's sections and Settings.
Glass {
    id: side
    Flickable {
        anchors.fill: parent
        anchors.margins: 12
        contentHeight: col.height
        clip: true
        Column {
            id: col
            width: parent.width
            spacing: 2
            Text { text: "Finstack"; color: Theme.text; font.pixelSize: 24; font.weight: Font.ExtraBold; leftPadding: 8; bottomPadding: 12 }
            // The DJ, front and centre.
            Rectangle {
                width: parent.width; height: 58; radius: 14
                property bool djOn: !!(win.music && win.music.dj)
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: Theme.accent }
                    GradientStop { position: 1; color: "#5b2c9f" }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter; x: 14
                    Text { text: parent.parent.djOn ? "DJ is on" : "DJ"; color: "white"; font.pixelSize: 15; font.weight: Font.Bold }
                    Text { text: parent.parent.djOn ? "Click to stop" : "Music picked for you"; color: Qt.rgba(1, 1, 1, 0.8); font.pixelSize: 12 }
                }
                MouseArea {
                    anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                    onClicked: core.call("music.dj", { accountId: win.musicAccount, on: !parent.djOn }, function(ok, r) { if (ok) win.music = r; else win.say(r.message) })
                }
            }
            Item { width: 1; height: 10 }
            SideRow { glyph: "▶"; label: "Media"; selected: win.page === "media" && !win.album; onClicked: win.open("media") }
            SideRow { glyph: "✦"; label: "For You"; selected: win.page === "foryou" && !win.album; onClicked: win.open("foryou") }
            SideRow { glyph: "⌕"; label: "Search"; selected: win.page === "search" && !win.album; onClicked: win.open("search") }
            Text { text: "YOUR MUSIC"; color: Theme.dim; font.pixelSize: 11; font.letterSpacing: 1.2; topPadding: 16; bottomPadding: 6; leftPadding: 10 }
            Repeater {
                model: [["♪", "Songs", "songs"], ["◉", "Albums", "albums"], ["☺", "Artists", "artists"], ["≡", "Playlists", "playlists"],
                        ["▦", "Genres", "genres"], ["⌂", "Local", "local"], ["📻", "Radio", "radio"]]
                SideRow { glyph: modelData[0]; label: modelData[1]; selected: win.page === modelData[2] && !win.album; onClicked: win.open(modelData[2]) }
            }
            Text { text: "MORE"; color: Theme.dim; font.pixelSize: 11; font.letterSpacing: 1.2; topPadding: 16; bottomPadding: 6; leftPadding: 10 }
            SideRow { glyph: "⚙"; label: "Settings"; selected: win.page === "settings"; onClicked: win.open("settings") }
            Text {
                visible: win.accounts.length > 0
                text: win.accounts.length ? (win.accounts[0].userName || win.accounts[0].username || "") + " on " + (win.accounts[0].server ? win.accounts[0].server.name : "") : ""
                color: Theme.dim; font.pixelSize: 12; topPadding: 18; leftPadding: 10; elide: Text.ElideRight; width: parent.width
            }
        }
    }
}
