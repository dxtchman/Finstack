import QtQuick

// A titled row of mix cards that scrolls sideways.
ItemRow {
    id: mr
    property var mixes: []
    items: mixes
    cardWidth: Math.round(poster * 1.12)
    itemHeight: cardWidth + 6 + 40 + 34
    delegate: MixCard { width: mr.cardWidth; mix: modelData; onClicked: mr.picked(modelData) }
}
