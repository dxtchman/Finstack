import QtQuick
import QtQuick.Controls

// Internet radio: your stations, then the most listened to, or what the search finds (radio-browser.info). A
// station plays like a song, live.
ListView {
    id: lv
    property string query: ""
    property var favorites: []
    property var found: null
    property string error: ""
    readonly property var favIds: favorites.map(function(s) { return s.id })
    readonly property var rows: {
        var out = []
        if (query === "" && favorites.length) {
            out.push({ heading: "Your stations" })
            favorites.forEach(function(s) { out.push({ station: s }) })
        }
        out.push({ heading: query === "" ? "Popular stations" : "Stations" })
        if (found) found.forEach(function(s) { out.push({ station: s }) })
        return out
    }
    onQueryChanged: search()
    Component.onCompleted: {
        core.call("radio.favorites", {}, function(ok, r) { if (ok) lv.favorites = r.stations || [] })
        search()
    }
    function search() {
        var asked = query
        found = null
        core.call("radio.search", { query: query, limit: 60 }, function(ok, r) {
            if (asked !== lv.query) return
            if (ok) { found = r.stations || []; error = "" } else { found = []; error = r.message }
        })
    }
    function play(s) { core.call("radio.play", { station: s }, win.musicDone) }
    function star(s, on) { core.call("radio.favorite", { station: s, on: on }, function(ok, r) { if (ok) lv.favorites = r.stations || []; else win.say(r.message) }) }
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    bottomMargin: win.bottomRoom
    model: rows
    ScrollBar.vertical: GlassScrollBar {}
    property real lastY: 0
    onContentYChanged: { win.scrolledBy(contentY - lastY, contentY - originY); lastY = contentY }
    footer: Item {
        width: lv.width
        height: lv.found === null || lv.error !== "" ? 70 : 0
        Spinner { anchors.centerIn: parent; visible: lv.found === null; size: 26 }
        Text { anchors.centerIn: parent; visible: lv.error !== ""; text: lv.error; color: Theme.error; font.pixelSize: Theme.bodyMedium }
    }
    delegate: Item {
        id: d
        width: lv.width
        height: modelData.heading ? 50 : 62
        readonly property var s: modelData.station || null
        readonly property bool fav: !!s && lv.favIds.indexOf(s.id) >= 0
        Text {
            visible: !!modelData.heading
            x: 20
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 10
            text: modelData.heading || ""
            color: Theme.text
            font.pixelSize: Theme.titleMedium
            font.weight: Font.DemiBold
        }
        Item {
            visible: !!d.s
            anchors.fill: parent
            Rectangle {
                anchors { fill: parent; leftMargin: 8; rightMargin: 8 }
                radius: 14
                color: Qt.rgba(1, 1, 1, press.pressed ? 0.08 : (press.containsMouse ? 0.045 : 0))
            }
            Press { id: press; target: null; onClicked: lv.play(d.s) }
            Cover { id: logo; x: 16; width: 48; height: 48; anchors.verticalCenter: parent.verticalCenter; radius: 6; placeholder: "radio"; source: d.s ? Theme.image(d.s) : ""; fillMode: Image.PreserveAspectFit }
            Column {
                anchors { left: logo.right; leftMargin: 12; right: starButton.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                Text { width: parent.width; text: d.s ? d.s.name || "" : ""; color: Theme.text; font.pixelSize: Theme.bodyLarge; elide: Text.ElideRight
                       font.weight: d.s && win.music.song && win.music.song.id === d.s.id ? Font.DemiBold : Font.Normal }
                Text {
                    width: parent.width
                    text: !d.s ? "" : [d.s.albumArtist || "", [d.s.codec || "", d.s.bitrate > 0 ? d.s.bitrate + " kbps" : ""].filter(function(x) { return x !== "" }).join(" ")].filter(function(x) { return x !== "" }).join(" · ")
                    visible: text !== ""
                    color: Theme.dim
                    font.pixelSize: Theme.bodySmall
                    elide: Text.ElideRight
                }
            }
            IconButton {
                id: starButton
                anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                icon: d.fav ? "star" : "starBorder"
                color: d.fav ? Theme.accent : Theme.dim
                onClicked: lv.star(d.s, !d.fav)
            }
        }
    }
}
