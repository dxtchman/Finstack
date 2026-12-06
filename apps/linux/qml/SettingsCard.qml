import QtQuick

// A group of settings on a glass card.
GlassCard {
    id: card
    default property alias content: col.data
    property string title: ""
    property string detail: ""
    width: parent ? parent.width : 600
    height: col.height + 16
    radius: Theme.cardRadius
    Column {
        id: col
        x: 16
        y: 8
        width: parent.width - 32
        Text { visible: card.title !== ""; topPadding: 6; text: card.title; color: Theme.text; font.pixelSize: Theme.titleSmall; font.weight: Font.DemiBold }
        Text { visible: card.detail !== ""; width: parent.width; text: card.detail; color: Theme.dim; font.pixelSize: Theme.bodySmall; wrapMode: Text.WordWrap; bottomPadding: 4 }
    }
}
