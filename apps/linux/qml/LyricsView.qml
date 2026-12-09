import QtQuick

// Lyrics in place of the record: timed ones follow the song (click a line to go there); words-only ones just scroll.
// Select (or hold or right-click a line) to pick up to six lines, then copy them as text or share them as a card:
// the picture goes to the clipboard and into the Pictures folder, with the words alongside.
Item {
    id: lv
    property var lines: []
    property bool timed: false
    property int current: -1
    property color accent: Theme.accent
    property string source: ""
    // For the card.
    property string title: ""
    property string artist: ""
    property string cover: ""
    property var tones: []
    readonly property int maxLines: 6
    property var picked: []
    readonly property bool picking: picked.length > 0
    // Selecting before any line is picked (the Select button).
    property bool selecting: false
    signal seek(real ms)
    signal shared(string message)
    onCurrentChanged: if (current >= 0 && !list.moving && !picking) list.positionViewAtIndex(Math.max(0, current - 2), ListView.Beginning)
    onLinesChanged: { picked = []; selecting = false }

    function isPicked(i) { return picked.indexOf(i) >= 0 }
    function toggle(i) {
        var p = picked.slice()
        var at = p.indexOf(i)
        if (at >= 0) p.splice(at, 1)
        else if (p.length < maxLines && lines[i].text) p.push(i)
        else if (p.length >= maxLines) shared("Up to " + maxLines + " lines")
        picked = p
    }
    function clear() { picked = []; selecting = false }
    function pickedText() {
        var t = picked.slice().sort(function(a, b) { return a - b }).map(function(i) { return lines[i].text })
        return t
    }
    // The plain words, then the song.
    function plain() { return pickedText().join("\n") + "\n\n— " + title + ", " + artist }

    function shareCard() {
        card.lines = pickedText()
        grabTries = 0
        grabTimer.start()
    }
    property int grabTries: 0
    Timer {
        id: grabTimer
        interval: 120
        repeat: true
        onTriggered: {
            lv.grabTries++
            // The cover may still be loading; wait a moment for it.
            if (coverArt.status === Image.Loading && lv.grabTries < 20) return
            stop()
            card.grabToImage(function(result) {
                var path = core.lyricCardPath()
                if (path && result.saveToFile(path)) {
                    core.copyShare(path, lv.plain())
                    lv.shared("Lyrics card copied; saved to " + path)
                } else {
                    lv.shared("Could not make the lyrics card")
                }
                lv.clear()
            })
        }
    }

    ListView {
        id: list
        anchors { left: parent.left; right: parent.right; top: parent.top; bottom: bar.top; bottomMargin: 6 }
        clip: true
        topMargin: 24
        bottomMargin: 24
        model: lv.lines
        boundsBehavior: Flickable.StopAtBounds
        highlightMoveDuration: 400
        delegate: Item {
            id: row
            readonly property bool on: lv.picked.indexOf(index) >= 0
            width: list.width
            height: label.implicitHeight
            Rectangle {
                anchors.fill: parent
                radius: 14
                color: Theme.alpha(lv.accent, 0.30)
                border.color: Theme.alpha(lv.accent, 0.55)
                border.width: 1
                opacity: row.on ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: 120 } }
            }
            Text {
                id: label
                width: parent.width
                leftPadding: row.on ? 10 : 0
                rightPadding: row.on ? 10 : 0
                topPadding: lv.timed ? 8 : 3
                bottomPadding: lv.timed ? 8 : 3
                text: modelData.text || "♪"
                wrapMode: Text.WordWrap
                font.pixelSize: lv.timed ? 24 : Theme.titleMedium
                font.weight: row.on || index === lv.current ? Font.Bold : Font.DemiBold
                color: row.on ? Theme.text : index === lv.current ? lv.accent : (lv.timed && index < lv.current ? Qt.rgba(1, 1, 1, 0.55) : lv.timed ? Qt.rgba(1, 1, 1, 0.35) : Theme.text)
            }
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                enabled: lv.picking || lv.selecting || (lv.timed && modelData.timeMs >= 0) || !!modelData.text
                cursorShape: lv.picking || lv.selecting ? Qt.PointingHandCursor : (lv.timed && modelData.timeMs >= 0 ? Qt.PointingHandCursor : Qt.ArrowCursor)
                onClicked: function(mouse) {
                    if (mouse.button === Qt.RightButton || lv.picking || lv.selecting) lv.toggle(index)
                    else if (lv.timed && modelData.timeMs >= 0) lv.seek(modelData.timeMs)
                }
                onPressAndHold: lv.toggle(index)
            }
        }
    }

    // Under the lyrics: where they came from and Select, or what is picked and what to do with it.
    Item {
        id: bar
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: Math.max(sourceText.implicitHeight, chips.height)
        Text {
            id: sourceText
            visible: !(lv.picking || lv.selecting)
            anchors { left: parent.left; verticalCenter: parent.verticalCenter }
            text: lv.source === "lrclib" ? "Lyrics from LRCLIB" : lv.source === "server" ? "Lyrics from your server" : ""
            color: Theme.dim
            font.pixelSize: Theme.labelSmall
        }
        Text {
            visible: lv.picking || lv.selecting
            anchors { left: parent.left; verticalCenter: parent.verticalCenter }
            text: lv.picking ? lv.picked.length + " of " + lv.maxLines + " lines" : "Pick up to " + lv.maxLines + " lines"
            color: Theme.dim
            font.pixelSize: Theme.labelMedium
        }
        Row {
            id: chips
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: 8
            Chip { visible: !(lv.picking || lv.selecting); small: true; icon: "share"; label: "Select to share"; onClicked: lv.selecting = true }
            Chip { visible: lv.picking || lv.selecting; small: true; label: "Cancel"; onClicked: lv.clear() }
            Chip { visible: lv.picking; small: true; label: "Copy text"; onClicked: { core.copyText(lv.plain()); lv.shared("Lyrics copied"); lv.clear() } }
            Chip { visible: lv.picking; small: true; selected: true; icon: "share"; label: "Share card"; onClicked: lv.shareCard() }
        }
    }

    // The card, drawn off to the side and saved as a picture.
    Item {
        id: card
        property var lines: []
        x: -3000
        width: 1080
        height: Math.max(1080, 90 + 150 + 50 + body.implicitHeight + 120 + 90)
        readonly property color c1: Qt.rgba((lv.tones[0] ? lv.tones[0].r : 0.23) * 0.55, (lv.tones[0] ? lv.tones[0].g : 0.12) * 0.55, (lv.tones[0] ? lv.tones[0].b : 0.43) * 0.55, 1)
        readonly property color c2: {
            var t = lv.tones[1] || lv.tones[0]
            return Qt.rgba((t ? t.r : 0.1) * 0.3, (t ? t.g : 0.06) * 0.3, (t ? t.b : 0.19) * 0.3, 1)
        }
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                orientation: Gradient.Vertical
                GradientStop { position: 0; color: card.c1 }
                GradientStop { position: 1; color: card.c2 }
            }
        }
        Image {
            id: coverArt
            x: 90; y: 90
            width: 150; height: 150
            source: lv.cover
            sourceSize.width: 300
            fillMode: Image.PreserveAspectCrop
            visible: status === Image.Ready
        }
        Text {
            x: coverArt.visible ? 276 : 90; y: 90
            width: 990 - x
            text: lv.title
            color: "white"
            font { pixelSize: 44; bold: true }
            elide: Text.ElideRight
        }
        Text {
            x: coverArt.visible ? 276 : 90; y: 154
            width: 990 - x
            text: lv.artist
            color: Qt.rgba(1, 1, 1, 0.75)
            font.pixelSize: 38
            elide: Text.ElideRight
        }
        Text {
            id: body
            x: 90; y: 290
            width: 900
            text: card.lines.join("\n")
            color: "white"
            wrapMode: Text.WordWrap
            lineHeight: 1.1
            font { pixelSize: card.lines.join("").length > 160 ? 58 : 72; bold: true }
        }
        Text {
            x: 90; y: card.height - 90 - 22
            text: "Firefin"
            color: Qt.rgba(1, 1, 1, 0.63)
            font { pixelSize: 32; bold: true }
        }
    }
}
