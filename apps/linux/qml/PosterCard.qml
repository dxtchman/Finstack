import QtQuick

// A 2:3 poster (or a 16:9 card for Continue watching and Next up) with the title underneath and a dim line under
// that. Under the mouse the picture grows a little.
Item {
    id: card
    property var item: null
    property bool wide: false
    property bool folder: false
    signal clicked()
    width: wide ? 300 : 160
    height: art.height + 6 + title.implicitHeight + (sub.text !== "" ? sub.implicitHeight : 0)
    z: press.containsMouse ? 2 : 0

    Cover {
        id: art
        width: card.width
        height: card.wide ? width * 9 / 16 : width * 1.5
        source: card.wide ? Theme.wideImage(card.item) : Theme.image(card.item)
        placeholder: card.folder ? "folder" : (card.item && card.item.type === "person" ? "person"
                   : card.item && ["series", "season", "episode"].indexOf(card.item.type) >= 0 ? "tv" : "movie")
        radius: Theme.cardRadius
        CardBadges { item: card.item; marks: !card.wide }
    }
    Text {
        id: title
        anchors { top: art.bottom; topMargin: 6 }
        width: parent.width
        text: Theme.cardTitle(card.item)
        color: Theme.text
        font.pixelSize: Theme.bodyMedium
        elide: Text.ElideRight
    }
    Text {
        id: sub
        anchors.top: title.bottom
        width: parent.width
        text: card.folder ? "" : Theme.cardSubtitle(card.item)
        color: Theme.dim
        font.pixelSize: Theme.bodySmall
        elide: Text.ElideRight
    }
    Press { id: press; target: art; hoverScale: 1.04; pressScale: 0.95; onClicked: card.clicked() }
}
