import QtQuick

// A mix: a genre's colours with its name, or four of its covers in a square, then its name and what it is.
Item {
    id: card
    property var mix: ({})
    property bool showText: true
    signal clicked()
    width: 180
    height: showText ? art.height + 6 + title.height + sub.height : art.height
    readonly property var covers: mix && mix.covers ? mix.covers.filter(function(c) { return !!c }) : []

    Item {
        id: art
        width: card.width
        height: width
        Rectangle {
            anchors.fill: parent
            radius: Theme.cardRadius
            visible: !!card.mix.c1
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Theme.hex(card.mix.c1, "#444") }
                GradientStop { position: 1; color: Theme.hex(card.mix.c2, "#222") }
            }
            rotation: 0
            Text {
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 14 }
                text: String(card.mix.title || "").replace(/ Mix$/, "")
                color: "white"
                font.pixelSize: Theme.titleLarge
                font.weight: Font.Bold
                wrapMode: Text.WordWrap
                maximumLineCount: 3
                elide: Text.ElideRight
            }
        }
        // Four covers as square tiles: only the card's outer corners are round.
        Cover {
            anchors.fill: parent
            visible: !card.mix.c1 && card.covers.length >= 4
            source: ""
            Grid {
                anchors.fill: parent
                columns: 2
                Repeater {
                    model: card.covers.length >= 4 ? card.covers.slice(0, 4) : []
                    Cover { width: art.width / 2; height: art.height / 2; radius: 0; source: modelData }
                }
            }
        }
        Cover {
            anchors.fill: parent
            visible: !card.mix.c1 && card.covers.length < 4
            source: card.covers.length ? card.covers[0] : ""
        }
    }
    Text {
        id: title
        visible: card.showText
        anchors { top: art.bottom; topMargin: 6 }
        width: parent.width
        text: card.mix.title || ""
        color: Theme.text
        font.pixelSize: Theme.bodyMedium
        font.weight: Font.DemiBold
        wrapMode: Text.WordWrap
        maximumLineCount: 2
        elide: Text.ElideRight
    }
    Text {
        id: sub
        visible: card.showText
        anchors.top: title.bottom
        width: parent.width
        text: card.mix.subtitle || ""
        color: Theme.dim
        font.pixelSize: Theme.bodySmall
        wrapMode: Text.WordWrap
        maximumLineCount: 2
        elide: Text.ElideRight
    }
    Press { target: art; hoverScale: 1.04; pressScale: 0.95; onClicked: card.clicked() }
}
