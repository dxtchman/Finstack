import QtQuick
import Qt5Compat.GraphicalEffects

// The spotlight at the top of Media: films and shows in their wide art, turning by themselves every seven seconds
// (not while the mouse is over it): the title's logo, what it is, a line of what it's about, Play and More.
Column {
    id: spot
    property var items: []
    property int current: 0
    width: parent ? parent.width : 800
    spacing: 8
    topPadding: 2
    readonly property real cardW: width - 32
    readonly property real cardH: Math.round(Math.min(440, cardW / 2.4))
    onItemsChanged: if (current >= items.length) current = 0

    Item {
        width: spot.width
        height: spot.cardH + 24
        HoverHandler { id: hover }
        ListView {
            id: pager
            anchors.fill: parent
            orientation: ListView.Horizontal
            interactive: false
            clip: true
            model: spot.items
            spacing: 16
            currentIndex: spot.current
            highlightRangeMode: ListView.StrictlyEnforceRange
            preferredHighlightBegin: 16
            preferredHighlightEnd: 16 + spot.cardW
            highlightMoveDuration: 650
            cacheBuffer: Math.max(0, spot.cardW * 2)   // the next slides' pictures load ahead
            delegate: Item {
                id: slide
                width: spot.cardW
                height: pager.height
                readonly property var it: modelData
                RectangularGlow {
                    anchors.fill: art
                    anchors.topMargin: 6
                    glowRadius: 14
                    spread: 0
                    color: Qt.rgba(0, 0, 0, 0.5)
                    cornerRadius: Theme.cardRadius + glowRadius
                }
                Cover {
                    id: art
                    width: spot.cardW
                    height: spot.cardH
                    y: 8
                    source: Theme.backdropImage(slide.it)
                    placeholder: "movie"
                    decodeSize: Math.min(1920, Math.ceil(width * 1.5))
                    Rectangle {
                        anchors.fill: parent
                        gradient: Gradient {
                            GradientStop { position: 0; color: "transparent" }
                            GradientStop { position: 0.45; color: Qt.rgba(0, 0, 0, 0.1) }
                            GradientStop { position: 1; color: Qt.rgba(0, 0, 0, 0.85) }
                        }
                    }
                    // A little shade behind the words on a wide card.
                    Rectangle {
                        anchors.fill: parent
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0; color: Qt.rgba(0, 0, 0, 0.35) }
                            GradientStop { position: 0.55; color: "transparent" }
                        }
                    }
                }
                Press { target: art; anchors.fill: art; hoverScale: 1; pressScale: 0.985; onClicked: win.openItem(slide.it) }
                Column {
                    id: words
                    anchors { left: art.left; bottom: art.bottom; margins: Math.round(Math.max(18, spot.cardH * 0.07)) }
                    width: Math.min(art.width * 0.5, 620)
                    spacing: 0
                    readonly property real logoH: Math.round(Math.max(58, spot.cardH * 0.18))
                    Image {
                        id: logo
                        width: parent.width * 0.8
                        height: words.logoH
                        source: Theme.images(slide.it).logo || ""
                        fillMode: Image.PreserveAspectFit
                        horizontalAlignment: Image.AlignLeft
                        verticalAlignment: Image.AlignBottom
                        asynchronous: true
                        sourceSize.height: words.logoH * 2
                        visible: source != "" && status !== Image.Error
                        mipmap: true
                    }
                    Text {
                        visible: !logo.visible
                        width: parent.width
                        text: slide.it ? slide.it.name || "" : ""
                        color: "white"
                        font.pixelSize: Math.round(Math.max(24, spot.cardH * 0.08))
                        font.weight: Font.Bold
                        wrapMode: Text.WordWrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                    Text {
                        topPadding: 10
                        width: parent.width
                        text: Theme.spotlightMeta(slide.it)
                        visible: text !== ""
                        color: Qt.rgba(1, 1, 1, 0.8)
                        font.pixelSize: Theme.labelMedium
                        font.weight: Font.Medium
                        elide: Text.ElideRight
                    }
                    Text {
                        topPadding: 6
                        width: parent.width
                        text: slide.it ? slide.it.overview || "" : ""
                        visible: text !== ""
                        color: Qt.rgba(1, 1, 1, 0.75)
                        font.pixelSize: spot.cardH > 360 ? Theme.bodyMedium : Theme.bodySmall
                        wrapMode: Text.WordWrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                        lineHeight: 1.1
                    }
                    Item { width: 1; height: 14 }
                    Row {
                        spacing: 10
                        PillButton {
                            icon: "play"
                            text: Theme.userData(slide.it).positionMs > 0 ? "Resume" : "Play"
                            onClicked: { if (slide.it.type === "movie") win.play(slide.it); else win.openItem(slide.it) }
                        }
                        PillButton { kind: "clear"; text: "More"; onClicked: win.openItem(slide.it) }
                    }
                }
            }
        }
        HeaderButton {
            x: 26
            y: 8 + spot.cardH / 2 - height / 2
            icon: "left"
            iconSize: 24
            onArt: true
            opacity: hover.hovered && spot.items.length > 1 ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: 160 } }
            onClicked: spot.current = (spot.current - 1 + spot.items.length) % spot.items.length
        }
        HeaderButton {
            anchors.right: parent.right
            anchors.rightMargin: 26
            y: 8 + spot.cardH / 2 - height / 2
            icon: "right"
            iconSize: 24
            onArt: true
            opacity: hover.hovered && spot.items.length > 1 ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: 160 } }
            onClicked: spot.current = (spot.current + 1) % spot.items.length
        }
    }
    // Which one it's on.
    Row {
        anchors.horizontalCenter: parent.horizontalCenter
        visible: spot.items.length > 1
        spacing: 6
        Repeater {
            model: spot.items.length
            Rectangle {
                width: index === spot.current ? 18 : 6
                height: 6
                radius: 3
                color: Qt.rgba(1, 1, 1, index === spot.current ? 0.9 : 0.3)
                Behavior on width { NumberAnimation { duration: 250; easing.type: Easing.OutCubic } }
                MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; onClicked: spot.current = index }
            }
        }
    }
    Timer {
        interval: 7000
        repeat: true
        running: spot.visible && spot.items.length > 1 && !hover.hovered
        onTriggered: spot.current = (spot.current + 1) % spot.items.length
    }
}
