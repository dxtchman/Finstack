import QtQuick

// One song in a list: its number or cover, name, who it's by, album, length. Click to play.
Rectangle {
    id: r
    property var song: ({})
    property int number: 0
    property bool showCover: true
    signal play()
    width: ListView.view ? ListView.view.width : 600
    height: 52
    radius: 10
    readonly property bool current: win.music && win.music.song && win.music.song.id === song.id
    color: area.containsMouse ? Theme.panel : "transparent"
    Row {
        anchors.verticalCenter: parent.verticalCenter
        x: 10; spacing: 12
        Item {
            width: 38; height: 38
            Text { anchors.centerIn: parent; visible: !r.showCover; text: r.current ? "♪" : r.number; color: r.current ? Theme.accent : Theme.dim; font.pixelSize: 13 }
            Rectangle {
                anchors.fill: parent; radius: 6; color: Theme.panel; clip: true; visible: r.showCover
                Image { anchors.fill: parent; source: Theme.image(r.song); fillMode: Image.PreserveAspectCrop; asynchronous: true; sourceSize.width: 80 }
            }
        }
        Column {
            width: r.width * 0.42
            anchors.verticalCenter: parent.verticalCenter
            Text { text: r.song.name || ""; color: r.current ? Theme.accent : Theme.text; font.pixelSize: 14; elide: Text.ElideRight; width: parent.width }
            Text { text: Theme.artistOf(r.song); color: Theme.dim; font.pixelSize: 12; elide: Text.ElideRight; width: parent.width }
        }
        Text { width: r.width * 0.3; anchors.verticalCenter: parent.verticalCenter; text: r.song.album || ""; color: Theme.dim; font.pixelSize: 13; elide: Text.ElideRight }
    }
    Text { anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
        text: Theme.time(r.song.runtimeMs); color: Theme.dim; font.pixelSize: 12 }
    MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: r.play() }
}
