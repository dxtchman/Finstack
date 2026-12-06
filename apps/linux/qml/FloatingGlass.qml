import QtQuick
import Qt5Compat.GraphicalEffects

// Glass floating over the page (the tab bar, the mini player, menus): what's behind it, blurred, under a whisper of
// the surface colour, with the edge and a soft shadow. [source] is the blurred copy of the page (lined up with the
// window); a panel must never be inside the page it shows. Without one it's the phone's clear glass: no blur, more tint.
Item {
    id: glass
    property Item source: null
    property real radius: height / 2
    property color tint: Theme.surface
    property real tintAlpha: 0.18
    property real strength: 1
    property bool shadow: true
    property real shadowAlpha: 0.5
    property real shadowSize: 18
    readonly property bool blurred: !!source

    // Where the panel sits on the blurred page, followed as the panel moves.
    property var watch: [x, y, width, height, parent ? parent.x : 0, parent ? parent.y : 0,
        parent && parent.parent ? parent.parent.x : 0, parent && parent.parent ? parent.parent.y : 0, source,
        source ? source.y : 0, source ? source.height : 0]
    onWatchChanged: place()
    Component.onCompleted: place()
    function place() {
        if (!source || width <= 0 || height <= 0) return
        var p = glass.mapToItem(source, 0, 0)
        crop.sourceRect = Qt.rect(p.x, p.y, width, height)
    }

    RectangularGlow {
        visible: glass.shadow
        anchors.fill: parent
        anchors.topMargin: 4
        glowRadius: glass.shadowSize
        spread: 0
        color: Qt.rgba(0, 0, 0, glass.shadowAlpha)
        cornerRadius: Math.min(glass.radius + glowRadius, Math.min(width, height) / 2 + glowRadius)
    }
    ShaderEffectSource {
        id: crop
        anchors.fill: parent
        visible: false
        sourceItem: glass.source
    }
    Rectangle { id: mask; anchors.fill: parent; radius: glass.radius; visible: false }
    OpacityMask { anchors.fill: parent; visible: glass.blurred; source: crop; maskSource: mask }
    Rectangle {
        anchors.fill: parent
        radius: glass.radius
        color: Theme.alpha(glass.tint, glass.blurred ? glass.tintAlpha : Math.min(0.85, glass.tintAlpha + 0.5))
    }
    Edge { anchors.fill: parent; radius: glass.radius; strength: glass.strength }
}
