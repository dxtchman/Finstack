import QtQuick
import QtQuick.Controls

// Adds songs to one of your playlists, or to a new one.
GlassDialog {
    id: pp
    property var ids: []
    property var lists: null
    property bool making: false
    title: making ? "New playlist" : "Add to playlist"
    function pick(songIds) {
        ids = songIds
        making = false
        lists = null
        open()
        core.call("music.playlists", { accountId: win.musicAccount, limit: 500 }, function(ok, r) { pp.lists = ok ? (r.items || []) : [] })
    }
    function finish(method, p) {
        p.accountId = win.musicAccount
        p.ids = ids
        core.call(method, p, function(ok, r) {
            if (ok) { win.musicVersion++; win.say(method === "music.playlist.create" ? "Made " + (r.playlist ? r.playlist.name : "the playlist") : "Added to " + (r.playlist ? r.playlist.name : "the playlist")) }
            else win.say(r.message)
        })
        close()
    }
    GlassField {
        id: nameField
        visible: pp.making
        width: parent ? parent.width : 380
        placeholderText: "Name"
        onAccepted: if (text.trim() !== "") pp.finish("music.playlist.create", { name: text.trim() })
    }
    ListView {
        visible: !pp.making
        width: parent ? parent.width : 380
        height: Math.min(360, contentHeight)
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: pp.lists ? [{ make: true }].concat(pp.lists) : []
        ScrollBar.vertical: GlassScrollBar {}
        delegate: Item {
            width: ListView.view.width
            height: 46
            Rectangle { anchors.fill: parent; radius: 12; color: Qt.rgba(1, 1, 1, rowPress.containsMouse ? 0.07 : 0) }
            Icon { id: ic; visible: !!modelData.make; x: 10; anchors.verticalCenter: parent.verticalCenter; name: "playlistAdd"; size: 22; color: Theme.accent }
            Text {
                anchors { left: modelData.make ? ic.right : parent.left; leftMargin: modelData.make ? 12 : 10; right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                text: modelData.make ? "New playlist" : (modelData.name || "")
                color: modelData.make ? Theme.accent : Theme.text
                font.pixelSize: Theme.bodyLarge
                elide: Text.ElideRight
            }
            Press {
                id: rowPress
                target: null
                onClicked: {
                    if (modelData.make) { pp.making = true; nameField.text = ""; nameField.forceActiveFocus() }
                    else pp.finish("music.playlist.add", { id: modelData.id })
                }
            }
        }
    }
    Spinner { visible: !pp.making && pp.lists === null; size: 24 }
    buttons: [
        PillButton { visible: pp.making; text: "Make it"; enabled: nameField.text.trim() !== ""; onClicked: pp.finish("music.playlist.create", { name: nameField.text.trim() }) },
        PillButton { kind: "text"; text: "Cancel"; onClicked: pp.close() }
    ]
}
