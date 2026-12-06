import QtQuick

// A genre: Play or Shuffle its songs (up to 1000), and its albums A to Z with the letter scrubber; its own search.
Item {
    id: pg
    property string family: ""
    property string genre: ""
    function play(shuffle) {
        core.call("music.songs", { accountId: win.musicAccount, family: family, sortBy: shuffle ? "random" : "album", limit: 1000 }, function(ok, r) {
            if (ok && r.items && r.items.length) win.playIds(r.items.map(function(s) { return s.id }), "", false)
            else if (!ok) win.say(r.message)
        })
    }
    BackBar { id: bar; width: parent.width; title: pg.genre; onBack: win.back() }
    SearchField { id: search; anchors.top: bar.bottom; x: 16; width: parent.width - 32; placeholder: "Search " + pg.genre }
    Row {
        id: head
        anchors { top: search.bottom; topMargin: 14; left: parent.left; leftMargin: 20 }
        spacing: 16
        Rectangle {
            width: 72
            height: 72
            radius: 18
            color: Theme.accent
            Icon { anchors.centerIn: parent; name: "music"; size: 36; color: Theme.accentInk }
        }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10
            Text { text: pg.genre; color: Theme.text; font.pixelSize: Theme.titleLarge; font.weight: Font.Bold }
            PlayShuffle { onPlay: pg.play(false); onShuffle: pg.play(true) }
        }
    }
    MusicGrid {
        anchors { left: parent.left; right: parent.right; top: head.bottom; topMargin: 16; bottom: parent.bottom }
        kind: "albums"
        extra: ({ family: pg.family })
        query: search.text.trim()
    }
}
