import QtQuick

// A titled row of albums that scrolls sideways.
ItemRow {
    id: ar
    cardWidth: Math.round(poster * 1.06)
    itemHeight: cardWidth + 6 + 38
    delegate: Item {
        width: ar.cardWidth
        height: ar.itemHeight
        Cover { id: art; width: parent.width; height: width; source: Theme.image(modelData) }
        Text { id: name; anchors { top: art.bottom; topMargin: 6 } width: parent.width; text: modelData.name || ""; color: Theme.text; font.pixelSize: Theme.bodyMedium; elide: Text.ElideRight }
        Text {
            anchors.top: name.bottom
            width: parent.width
            text: [modelData.albumArtist || "", modelData.year > 0 ? String(modelData.year) : ""].filter(function(s) { return s !== "" }).join(" · ")
            color: Theme.dim
            font.pixelSize: Theme.bodySmall
            elide: Text.ElideRight
        }
        Press { target: art; hoverScale: 1.04; pressScale: 0.95; onClicked: win.openAlbum(modelData.id) }
    }
}
