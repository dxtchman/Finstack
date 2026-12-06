import QtQuick

// An episode: its still (click it to play), the number and name, the length and what happens.
Item {
    id: row
    property var item: null
    height: 112
    Rectangle {
        anchors.fill: parent
        radius: 18
        color: Qt.rgba(1, 1, 1, press.containsMouse ? 0.045 : 0)
        Behavior on color { ColorAnimation { duration: 120 } }
    }
    Press { id: press; target: null; onClicked: win.openItem(row.item) }
    Cover {
        id: still
        x: 8
        y: 8
        width: 170
        height: 96
        radius: 14
        placeholder: "tv"
        source: Theme.wideImage(row.item)
        CardBadges { item: row.item }
        Rectangle {
            anchors.centerIn: parent
            width: 40
            height: 40
            radius: 20
            color: Qt.rgba(0, 0, 0, playPress.containsMouse ? 0.55 : 0.35)
            Icon { anchors.centerIn: parent; name: "play"; size: 26; color: "white" }
        }
    }
    Press { id: playPress; target: still; anchors.fill: still; hoverScale: 1.03; pressScale: 0.95; onClicked: win.playVideo(row.item) }
    Column {
        anchors { left: still.right; leftMargin: 14; right: parent.right; rightMargin: 12; top: still.top; topMargin: 2 }
        spacing: 2
        Text {
            width: parent.width
            text: !row.item ? "" : (row.item.index >= 0 ? (row.item.indexEnd > row.item.index ? row.item.index + "–" + row.item.indexEnd + ". " : row.item.index + ". ") : "") + (row.item.name || "")
            color: Theme.text
            font.pixelSize: Theme.titleSmall
            font.weight: Font.DemiBold
            elide: Text.ElideRight
        }
        Text { visible: text !== ""; text: Theme.runtime(row.item ? row.item.runtimeMs : 0); color: Theme.dim; font.pixelSize: Theme.bodySmall }
        Text {
            width: parent.width
            text: row.item ? row.item.overview || "" : ""
            color: Theme.dim
            font.pixelSize: Theme.bodySmall
            wrapMode: Text.WordWrap
            maximumLineCount: 3
            elide: Text.ElideRight
        }
    }
}
