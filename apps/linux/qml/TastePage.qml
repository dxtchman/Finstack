import QtQuick
import QtQuick.Controls

// Sonic Adventure: pick two songs and the music travels from one to the other. (Your taste profile is on the Stats
// page now; Main opens that for "taste" without mode "adventure".)
Item {
    id: pg
    property string mode: "adventure"
    property var from: win.music ? win.music.song || null : null
    property var to: null
    property string picking: from ? "to" : "from"
    property var results: []
    property bool busy: false
    property string problem: ""
    readonly property real column: Math.min(820, width - 40)

    function go() {
        if (!from || !to || busy) return
        busy = true
        problem = ""
        core.call("music.adventure", { accountId: win.musicAccount, from: from.id, to: to.id }, function(ok, r) {
            busy = false
            if (!ok) { problem = r.message; return }
            win.playIds((r.songs || []).map(function(s) { return s.id }), "", false)
            win.back()
        })
    }
    Timer {
        id: searchTimer
        interval: 250
        onTriggered: {
            var q = search.text.trim()
            if (q === "") { pg.results = []; return }
            core.call("music.search", { accountId: win.musicAccount, query: q, limit: 30 }, function(ok, r) { if (ok && search.text.trim() === q) pg.results = r.songs || [] })
        }
    }

    BackBar { id: bar; width: parent.width; title: "Sonic Adventure"; onBack: win.back() }

    Item {
        anchors { left: parent.left; right: parent.right; top: bar.bottom; bottom: parent.bottom }
        Column {
            id: advHead
            x: (parent.width - pg.column) / 2
            width: pg.column
            spacing: 10
            Text { width: parent.width; text: "Pick two songs. The music travels from one to the other, a little at a time."; color: Theme.dim; font.pixelSize: Theme.bodyMedium; wrapMode: Text.WordWrap }
            Repeater {
                model: [["from", "From"], ["to", "To"]]
                GlassCard {
                    width: advHead.width
                    height: 64
                    radius: 18
                    lens: pg.picking === modelData[0]
                    readonly property var song: modelData[0] === "from" ? pg.from : pg.to
                    Text { id: lbl; x: 16; anchors.verticalCenter: parent.verticalCenter; text: modelData[1]; color: Theme.dim; font.pixelSize: Theme.labelLarge; width: 50 }
                    Cover { id: art; anchors { left: lbl.right; verticalCenter: parent.verticalCenter } width: 44; height: 44; radius: 6; source: Theme.image(parent.song); visible: !!parent.song }
                    Text {
                        anchors { left: parent.song ? art.right : lbl.right; leftMargin: 12; right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
                        text: parent.song ? parent.song.name + "  ·  " + Theme.artistOf(parent.song) : "Search for a song below"
                        color: parent.song ? Theme.text : Theme.dim
                        font.pixelSize: Theme.bodyLarge
                        elide: Text.ElideRight
                    }
                    Press { hoverScale: 1; pressScale: 0.98; onClicked: { pg.picking = modelData[0]; search.focusSearch() } }
                }
            }
            SearchField { id: search; width: parent.width; placeholder: pg.picking === "from" ? "The song to start from" : "The song to end at"; onTextChanged: searchTimer.restart() }
            Row {
                spacing: 10
                PillButton { icon: "explore"; text: "Go"; busy: pg.busy; enabled: !!pg.from && !!pg.to; onClicked: pg.go() }
                Text { visible: pg.problem !== ""; text: pg.problem; color: Theme.error; font.pixelSize: Theme.bodySmall; anchors.verticalCenter: parent.verticalCenter; width: advHead.width - 120; wrapMode: Text.WordWrap }
            }
        }
        ListView {
            anchors { left: parent.left; right: parent.right; top: advHead.bottom; topMargin: 10; bottom: parent.bottom }
            clip: true
            bottomMargin: win.bottomRoom
            model: pg.results
            delegate: Item {
                width: ListView.view.width
                height: 58
                SongRow {
                    x: (parent.width - pg.column) / 2
                    width: pg.column
                    song: modelData
                    showMenu: false
                    onPlay: {
                        if (pg.picking === "from") { pg.from = modelData; pg.picking = "to" }
                        else pg.to = modelData
                        search.clear()
                    }
                }
            }
        }
    }
}
