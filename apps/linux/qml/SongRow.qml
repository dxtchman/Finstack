import QtQuick

// A song in a list: its cover (or its track number on an album), the name, a dim "artist · album", the time, and
// a ⋮ menu. The song playing is in semibold. Click to play.
Item {
    id: row
    property var song: ({})
    property string lead: ""          // the track number; empty shows the cover
    property bool useLead: false
    property bool showAlbum: true
    property bool showMenu: true
    property var menuOptions: ({})
    property string extraLine: ""
    signal play()
    width: ListView.view ? ListView.view.width : 600
    height: 58
    readonly property bool current: !!win.music && !!win.music.song && !!song && win.music.song.id === song.id

    Rectangle {
        anchors { fill: parent; leftMargin: 8; rightMargin: 8 }
        radius: 14
        color: Qt.rgba(1, 1, 1, press.pressed ? 0.08 : (press.containsMouse ? 0.045 : 0))
        Behavior on color { ColorAnimation { duration: 120 } }
    }
    // A click plays it; a right-click opens its menu.
    Press {
        id: press
        target: null
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: function(m) {
            if (m && m.button === Qt.RightButton) { if (row.showMenu) win.songMenu(press, m.x, m.y, row.song, row.menuOptions) }
            else row.play()
        }
    }
    Item {
        id: leadBox
        x: 16
        width: row.useLead ? 28 : 44
        height: 44
        anchors.verticalCenter: parent.verticalCenter
        Text {
            anchors.centerIn: parent
            visible: row.useLead
            text: row.lead
            color: row.current ? Theme.accent : Theme.dim
            font.pixelSize: Theme.bodyMedium
            font.weight: row.current ? Font.DemiBold : Font.Normal
        }
        Cover {
            anchors.fill: parent
            visible: !row.useLead
            source: Theme.image(row.song)
            radius: 6
        }
    }
    Column {
        anchors { left: leadBox.right; leftMargin: 12; right: time.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
        Text {
            width: parent.width
            text: row.song ? row.song.name || "" : ""
            color: Theme.text
            font.pixelSize: Theme.bodyLarge
            font.weight: row.current ? Font.DemiBold : Font.Normal
            elide: Text.ElideRight
        }
        Text {
            width: parent.width
            text: row.extraLine !== "" ? row.extraLine : [Theme.artistOf(row.song), row.showAlbum && row.song ? row.song.album || "" : ""].filter(function(s) { return s !== "" }).join(" · ")
            visible: text !== ""
            color: Theme.dim
            font.pixelSize: Theme.bodySmall
            elide: Text.ElideRight
        }
    }
    Text {
        id: time
        anchors { right: menuButton.visible ? menuButton.left : parent.right; rightMargin: menuButton.visible ? 2 : 20; verticalCenter: parent.verticalCenter }
        text: row.song && row.song.runtimeMs > 0 ? Theme.time(row.song.runtimeMs) : ""
        color: Theme.dim
        font.pixelSize: Theme.labelMedium
        font.weight: Font.Medium
    }
    IconButton {
        id: menuButton
        visible: row.showMenu
        anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
        size: 40
        iconSize: 22
        icon: "more"
        color: Theme.dim
        onClicked: win.songMenu(menuButton, menuButton.width, menuButton.height * 0.7, row.song, row.menuOptions)
    }
}
