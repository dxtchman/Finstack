import QtQuick
import QtQuick.Controls

// What Finstack has learned of your taste (listens, the artists and genres you lean toward, what's left out), or
// with mode "adventure", Sonic Adventure: pick two songs and the music travels from one to the other.
Item {
    id: pg
    property string mode: ""
    property var taste: null
    property var picks: null
    property var blocked: []
    // Sonic Adventure.
    property var from: win.music ? win.music.song || null : null
    property var to: null
    property string picking: from ? "to" : "from"
    property var results: []
    property bool busy: false
    property string problem: ""
    readonly property real column: Math.min(820, width - 40)

    Component.onCompleted: {
        if (mode === "adventure") return
        core.call("music.taste.picks", { accountId: win.musicAccount }, function(ok, r) { if (ok) pg.picks = r })
        core.call("music.taste", { accountId: win.musicAccount }, function(ok, r) { pg.taste = ok ? r : {} })
        core.call("music.blocked", { accountId: win.musicAccount }, function(ok, r) { if (ok) pg.blocked = r.blocked || [] })
    }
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

    BackBar { id: bar; width: parent.width; title: pg.mode === "adventure" ? "Sonic Adventure" : "Your taste"; onBack: win.back() }

    // ------------------------------------------------------------ Sonic Adventure
    Item {
        visible: pg.mode === "adventure"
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

    // ------------------------------------------------------------ your taste
    Flickable {
        visible: pg.mode !== "adventure"
        anchors { left: parent.left; right: parent.right; top: bar.bottom; bottom: parent.bottom }
        contentHeight: tasteCol.height + win.bottomRoom
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: GlassScrollBar {}
        Column {
            id: tasteCol
            x: (parent.width - pg.column) / 2
            width: pg.column
            spacing: 12
            Spinner { visible: pg.taste === null; size: 28; anchors.horizontalCenter: parent.horizontalCenter }
            GlassCard {
                visible: !!pg.picks
                width: parent.width
                height: 70
                radius: Theme.cardRadius
                Column {
                    x: 16
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 32
                    Text { text: "Your favorite genres and artists"; color: Theme.text; font.pixelSize: Theme.titleSmall; font.weight: Font.DemiBold }
                    Text { width: parent.width; text: pg.picks ? pg.picks.describe || "None picked yet" : ""; color: Theme.dim; font.pixelSize: Theme.bodySmall; elide: Text.ElideRight }
                }
            }
            Row {
                visible: !!pg.taste
                width: parent.width
                spacing: 10
                Repeater {
                    model: pg.taste ? [[pg.taste.listens || 0, "Listens"], [pg.taste.liked || 0, "Songs liked"], [pg.blocked.length, "Left out"]] : []
                    GlassCard {
                        width: (tasteCol.width - 20) / 3
                        height: 76
                        radius: Theme.cardRadius
                        Column {
                            x: 14
                            anchors.verticalCenter: parent.verticalCenter
                            Text { text: Theme.count(modelData[0]); color: Theme.accent; font.pixelSize: 24; font.weight: Font.Bold }
                            Text { text: modelData[1]; color: Theme.dim; font.pixelSize: Theme.bodySmall }
                        }
                    }
                }
            }
            Repeater {
                model: pg.taste ? [["Artists you lean toward", pg.taste.artists || []], ["Genres", pg.taste.genres || []]] : []
                Column {
                    visible: modelData[1].length > 0
                    width: tasteCol.width
                    spacing: 8
                    SectionTitle { text: modelData[0] }
                    Repeater {
                        model: modelData[1]
                        Column {
                            width: tasteCol.width
                            spacing: 4
                            Text { text: String(modelData.name || "").charAt(0).toUpperCase() + String(modelData.name || "").slice(1); color: Theme.text; font.pixelSize: Theme.bodyMedium }
                            Rectangle {
                                width: parent.width * Math.max(0.04, Math.min(1, modelData.share || 0))
                                height: 6
                                radius: 3
                                color: Theme.accent
                            }
                        }
                    }
                }
            }
            SectionTitle { visible: pg.blocked.length > 0; text: "Left out" }
            Repeater {
                model: pg.blocked
                Item {
                    width: tasteCol.width
                    height: 44
                    Text { anchors.verticalCenter: parent.verticalCenter; text: (modelData.kind === "artist" ? "Artist: " : "") + (modelData.name || ""); color: Theme.text; font.pixelSize: Theme.bodyLarge }
                    PillButton {
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        kind: "text"
                        text: "Allow"
                        onClicked: core.call("music.unblock", { accountId: win.musicAccount, kind: modelData.kind, id: modelData.id }, function(ok, r) {
                            if (ok) { pg.blocked = r.blocked || []; win.musicVersion++ }
                        })
                    }
                }
            }
            Text {
                visible: !!pg.taste && !(pg.taste.listens > 0)
                width: parent.width
                topPadding: 8
                text: "Finstack learns as you listen: songs you play through count for them, songs you skip against."
                color: Theme.dim
                font.pixelSize: Theme.bodyMedium
                wrapMode: Text.WordWrap
            }
        }
    }
}
