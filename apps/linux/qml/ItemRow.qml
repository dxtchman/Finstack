import QtQuick

// A titled row that scrolls sideways: posters, or wide cards. Round glass arrows page through it under the mouse;
// a sideways wheel or touchpad scrolls it.
Column {
    id: row
    property string title: ""
    property var items: []
    property bool wide: false
    // A wider window gets bigger cards.
    readonly property real poster: Math.round(Math.max(150, Math.min(200, (width - 32) / 7.6)))
    property real cardWidth: wide ? Math.round(poster * 1.85) : poster
    property Component delegate: null
    property real itemHeight: wide ? cardWidth * 9 / 16 + 46 : cardWidth * 1.5 + 46
    signal picked(var item)
    width: parent ? parent.width : 800
    visible: items && items.length > 0

    Text {
        leftPadding: 16
        rightPadding: 16
        topPadding: 20
        bottomPadding: 10
        width: parent.width
        text: row.title
        color: Theme.text
        font.pixelSize: Theme.titleMedium
        font.weight: Font.DemiBold
        elide: Text.ElideRight
    }
    Item {
        width: parent.width
        height: row.itemHeight
        HoverHandler { id: hover }
        ListView {
            id: list
            anchors.fill: parent
            orientation: ListView.Horizontal
            spacing: 12
            leftMargin: 16
            rightMargin: 16
            interactive: false
            clip: false
            cacheBuffer: 600
            model: row.items
            delegate: row.delegate ? row.delegate : posterDelegate
            Behavior on contentX { id: glide; enabled: false; NumberAnimation { duration: 420; easing.type: Easing.OutCubic } }
            readonly property real maxX: Math.max(-leftMargin, contentWidth - width + rightMargin)
            function slide(d) {
                glide.enabled = true
                contentX = Math.max(-leftMargin, Math.min(maxX, contentX + d))
                glideOff.restart()
            }
            Timer { id: glideOff; interval: 450; onTriggered: glide.enabled = false }
        }
        Component {
            id: posterDelegate
            PosterCard { item: modelData; wide: row.wide; width: row.cardWidth; onClicked: row.picked(modelData) }
        }
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.NoButton
            onWheel: function(w) {
                if (Math.abs(w.angleDelta.x) > Math.abs(w.angleDelta.y)) list.contentX = Math.max(-list.leftMargin, Math.min(list.maxX, list.contentX - w.angleDelta.x))
                else w.accepted = false
            }
        }
        HeaderButton {
            x: 8
            y: (row.wide ? row.cardWidth * 9 / 16 : row.cardWidth * 1.5) / 2 - height / 2
            icon: "left"
            iconSize: 24
            onArt: true
            opacity: hover.hovered && list.contentX > -list.leftMargin + 1 ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: 160 } }
            onClicked: list.slide(-(list.width - 120))
        }
        HeaderButton {
            anchors.right: parent.right
            anchors.rightMargin: 8
            y: (row.wide ? row.cardWidth * 9 / 16 : row.cardWidth * 1.5) / 2 - height / 2
            icon: "right"
            iconSize: 24
            onArt: true
            opacity: hover.hovered && list.contentX < list.maxX - 1 ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: 160 } }
            onClicked: list.slide(list.width - 120)
        }
    }
}
