import QtQuick

// The letter scrubber: # and A to Z down the right edge in a thin glass capsule. Click or drag on it to jump; a
// letter the list doesn't have goes to the next one it does. A glass bubble shows the letter by the pointer.
// letters: [{letter, start}].
Item {
    id: sc
    property var letters: []
    signal pick(int start)
    readonly property var all: ["#", "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z"]
    readonly property var starts: { var m = {}; for (var i = 0; i < letters.length; i++) m[letters[i].letter] = letters[i].start; return m }
    // Each letter's start, or the next letter's that the list has.
    readonly property var target: {
        var last = letters.length ? letters[letters.length - 1].start : 0
        var out = []
        for (var i = 0; i < all.length; i++) {
            var t = -1
            for (var j = i; j < all.length && t < 0; j++) if (starts[all[j]] !== undefined) t = starts[all[j]]
            out.push(t < 0 ? last : t)
        }
        return out
    }
    property int active: -1
    onActiveChanged: win.scrubbing = active >= 0
    property real touchY: 0
    visible: letters.length > 1

    function pickAt(y) {
        touchY = Math.max(0, Math.min(strip.height, y))
        var p = strip.mapToItem(win.contentItem, 0, touchY)
        bubble.at = Qt.point(p.x, Math.max(36, Math.min(win.height - 36, p.y)))
        var i = Math.max(0, Math.min(all.length - 1, Math.floor(y / strip.height * all.length)))
        if (i !== active) {
            active = i
            sc.pick(target[i])
        }
    }

    // The bubble, beside the pointer: over the window, outside the page its glass shows.
    Item {
        id: bubble
        parent: win.contentItem
        z: 40
        visible: sc.active >= 0
        width: 64
        height: 64
        property point at: Qt.point(0, 0)
        x: at.x - width - 18
        y: at.y - height / 2
        FloatingGlass { anchors.fill: parent; source: win.glassSource; tint: Theme.surfaceHigh; tintAlpha: 0.6; shadowSize: 10 }
        Text {
            anchors.centerIn: parent
            text: sc.active >= 0 ? sc.all[sc.active] : ""
            color: Theme.text
            font.pixelSize: 28
            font.weight: Font.DemiBold
        }
    }
    Item {
        id: strip
        anchors { right: parent.right; rightMargin: 6; top: parent.top; bottom: parent.bottom }
        width: 22
        GlassCard { anchors.fill: parent; radius: 11; hovered: area.containsMouse }
        Column {
            anchors.fill: parent
            anchors.topMargin: 6
            anchors.bottomMargin: 6
            Repeater {
                model: sc.all
                Text {
                    width: strip.width
                    height: (strip.height - 12) / sc.all.length
                    text: modelData
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    font.pixelSize: 10
                    font.weight: index === sc.active ? Font.Bold : Font.Medium
                    color: index === sc.active ? Theme.accent : (sc.starts[modelData] !== undefined ? Theme.alpha(Theme.text, 0.85) : Theme.alpha(Theme.dim, 0.35))
                }
            }
        }
        MouseArea {
            id: area
            anchors.fill: parent
            anchors.leftMargin: -6
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            preventStealing: true
            onPressed: function(m) { sc.pickAt(m.y) }
            onPositionChanged: function(m) { if (pressed) sc.pickAt(m.y) }
            onReleased: sc.active = -1
            onCanceled: sc.active = -1
        }
    }
}
