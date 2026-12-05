import QtQuick
import QtQuick.Controls

// Media: the spotlight, Quick movie, and the rows (continue watching, next up, picks, latest in each library).
Flickable {
    id: home
    contentHeight: col.height + 40
    clip: true
    property var rows: []
    property var spotlight: []
    property int spot: 0
    property var quick: null
    property string quickText: ""
    property bool asking: false

    function load() {
        core.call("home.rows", { tab: "movies_tv" }, function(ok, r) {
            if (!ok) { win.say(r.message); return }
            var list = [], hero = []
            for (var i = 0; i < r.rows.length; i++) {
                if (r.rows[i].style === "hero") hero = r.rows[i].items
                else list.push(r.rows[i])
            }
            rows = list; spotlight = hero
        })
    }
    function play(item) {
        if (item.type === "movie" || item.type === "episode") win.playVideo(item)
        else if (item.type === "series") core.call("tv.nextUp", { accountId: item.accountId, seriesId: item.id }, function(ok, r) {
            if (ok && r.items && r.items.length) win.playVideo(r.items[0]); else win.say("Nothing up next in " + item.name)
        })
    }
    function ask(text) {
        asking = true
        core.call("media.quick", { accountId: win.mediaAccount, text: text, skip: quick ? [quick.pick.id] : [] }, function(ok, r) {
            asking = false
            if (ok) quick = r; else win.say(r.message)
        })
    }
    Component.onCompleted: load()
    Timer { interval: 7000; running: spotlight.length > 1; repeat: true; onTriggered: spot = (spot + 1) % spotlight.length }

    Column {
        id: col
        width: parent.width
        spacing: 26
        // The spotlight.
        Item {
            visible: spotlight.length > 0
            width: parent.width; height: visible ? Math.min(460, width * 0.42) : 0
            property var s: spotlight.length ? spotlight[Math.min(spot, spotlight.length - 1)] : null
            Rectangle {
                anchors.fill: parent; radius: Theme.radius; clip: true; color: Theme.panel
                Image { anchors.fill: parent; source: parent.parent.s && parent.parent.s.images ? parent.parent.s.images.backdrop || "" : ""; fillMode: Image.PreserveAspectCrop; asynchronous: true }
                Rectangle {
                    anchors.fill: parent
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0; color: Qt.rgba(0, 0, 0, 0.85) }
                        GradientStop { position: 0.6; color: "transparent" }
                    }
                }
            }
            Column {
                anchors { left: parent.left; bottom: parent.bottom; margins: 32 }
                width: parent.width * 0.45
                spacing: 10
                Image { source: parent.parent.s && parent.parent.s.images ? parent.parent.s.images.logo || "" : ""; height: 80; width: parent.width; fillMode: Image.PreserveAspectFit; horizontalAlignment: Image.AlignLeft; visible: status === Image.Ready }
                Text { visible: !(parent.parent.s && parent.parent.s.images && parent.parent.s.images.logo); text: parent.parent.s ? parent.parent.s.name : ""; color: "white"; font.pixelSize: 36; font.weight: Font.Bold; width: parent.width; wrapMode: Text.WordWrap }
                Text { text: parent.parent.s ? [parent.parent.s.year > 0 ? parent.parent.s.year : "", parent.parent.s.officialRating || "", (parent.parent.s.genres || []).slice(0, 3).join(", ")].filter(function(x) { return x !== "" }).join("  ·  ") : ""; color: Theme.dim; font.pixelSize: 14 }
                Text { text: parent.parent.s ? parent.parent.s.overview || "" : ""; color: Theme.text; font.pixelSize: 14; width: parent.width; wrapMode: Text.WordWrap; maximumLineCount: 3; elide: Text.ElideRight }
                Row {
                    spacing: 10
                    Button { text: "▶  Play"; onClicked: home.play(parent.parent.parent.s) }
                }
            }
        }
        // Quick movie.
        Glass {
            width: parent.width; height: qcol.implicitHeight + 32
            Column {
                id: qcol
                anchors { left: parent.left; right: parent.right; top: parent.top; margins: 16 }
                spacing: 10
                Text { text: "Quick movie"; color: Theme.text; font.pixelSize: 18; font.weight: Font.Bold }
                Row {
                    spacing: 8
                    Repeater {
                        model: ["Something funny", "A short thriller", "80s action", "Scary", "Surprise me"]
                        Chip { label: modelData; onClicked: home.ask(modelData === "Surprise me" ? "" : modelData) }
                    }
                }
                Row {
                    spacing: 8; width: parent.width
                    TextField { id: quickField; width: parent.width - 100; placeholderText: "What are you in the mood for?"; onAccepted: home.ask(text) }
                    Button { text: asking ? "…" : "Ask"; onClicked: home.ask(quickField.text) }
                }
                Row {
                    visible: !!quick
                    spacing: 16
                    Poster { item: quick ? quick.pick : ({}); onClicked: home.play(quick.pick) }
                    Column {
                        spacing: 8; width: qcol.width - 180
                        Text { text: quick ? quick.reply : ""; color: Theme.text; font.pixelSize: 15; wrapMode: Text.WordWrap; width: parent.width }
                        Row {
                            spacing: 8
                            Button { text: "▶  Play"; onClicked: home.play(quick.pick) }
                            Button { text: "Another one"; flat: true; onClicked: home.ask(quickField.text) }
                        }
                    }
                }
            }
        }
        Repeater {
            model: rows
            PosterRow { title: modelData.title; items: modelData.items; wide: modelData.style === "wide"; onPicked: function(item) { home.play(item) } }
        }
    }
}
