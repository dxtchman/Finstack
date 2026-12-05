import QtQuick

// A film, show or album: its picture and name; a click opens or plays it.
Item {
    id: p
    property var item: ({})
    property bool wide: false
    property bool square: false
    signal clicked()
    width: wide ? 260 : 150
    height: art.height + 44
    Rectangle {
        id: art
        width: parent.width
        height: wide ? width * 9 / 16 : square ? width : width * 1.5
        radius: 12
        color: Theme.panel
        clip: true
        Image {
            anchors.fill: parent
            source: p.wide && p.item.images && p.item.images.backdrop ? p.item.images.backdrop : Theme.image(p.item)
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            sourceSize.width: 400
        }
        Rectangle { anchors.fill: parent; radius: 12; color: "transparent"; border.color: area.containsMouse ? Theme.accent : Theme.rim; border.width: area.containsMouse ? 2 : 1 }
        Rectangle {
            visible: !!(p.item.userData && p.item.userData.positionMs > 0 && p.item.runtimeMs > 0)
            anchors { left: parent.left; bottom: parent.bottom; margins: 6 }
            height: 4; radius: 2; color: Theme.accent
            width: visible ? (parent.width - 12) * Math.min(1, p.item.userData.positionMs / p.item.runtimeMs) : 0
        }
    }
    Text { anchors { top: art.bottom; topMargin: 6 }
        width: parent.width; text: p.item.seriesName && p.item.type === "episode" ? p.item.seriesName : (p.item.name || ""); color: Theme.text; font.pixelSize: 13; elide: Text.ElideRight }
    Text { anchors { top: art.bottom; topMargin: 24 }
        width: parent.width; text: p.item.type === "episode" ? (p.item.name || "") : (p.item.year > 0 ? p.item.year : (p.item.albumArtist || "")); color: Theme.dim; font.pixelSize: 12; elide: Text.ElideRight }
    MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: p.clicked() }
}
