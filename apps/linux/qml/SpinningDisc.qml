import QtQuick
import Qt5Compat.GraphicalEffects

// The song as a spinning picture disc (Sonicwave's): its cover printed on a record, with fine grooves, a label ring
// and the spindle hole, turning while the song plays (an unhurried 8 seconds a turn, so the art stays easy to see)
// and coasting to a stop on pause, like something with weight. The light on it doesn't turn, so it reads as a real,
// shiny disc.
Item {
    id: disc
    property string url: ""
    property bool playing: false
    property real speed: 1
    property real angle: 0
    property real vel: 0
    readonly property real target: playing ? 45 * Math.max(0.5, Math.min(2, speed)) : 0

    Timer {
        id: spin
        interval: 16
        repeat: true
        running: disc.visible && (disc.playing || Math.abs(disc.vel) >= 0.3)
        property real last: 0
        onRunningChanged: last = 0
        onTriggered: {
            var now = Date.now()
            if (last > 0) {
                var dt = Math.min(0.05, (now - last) / 1000)
                disc.vel += (disc.target - disc.vel) * Math.min(1, dt * 1.8)
                disc.angle = (disc.angle + disc.vel * dt) % 360
                if (!disc.playing && Math.abs(disc.vel) < 0.3) disc.vel = 0
            }
            last = now
        }
    }
    Item {
        id: face
        anchors.fill: parent
        layer.enabled: true
        layer.effect: OpacityMask { maskSource: Rectangle { width: face.width; height: face.height; radius: width / 2 } }
        Rectangle { anchors.fill: parent; color: Theme.surfaceHigh }
        // A touch larger than the disc, so covers with a thin white frame don't show it as a square edge going round.
        SmoothArt { anchors.fill: parent; url: disc.url; rotation: disc.angle; scale: 1.1 }
    }
    // The grooves, rings and light don't turn: drawn once for this size.
    Canvas {
        anchors.fill: parent
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            var c = getContext("2d")
            c.reset()
            var r = Math.min(width, height) / 2, cx = width / 2, cy = height / 2
            if (r < 10) return
            function ring(rr, w, color) { c.lineWidth = w; c.strokeStyle = color; c.beginPath(); c.arc(cx, cy, rr, 0, Math.PI * 2); c.stroke() }
            function dot(rr, color) { c.fillStyle = color; c.beginPath(); c.arc(cx, cy, rr, 0, Math.PI * 2); c.fill() }
            // Grooves: very fine rings over the picture, a little stronger every so often like the tracks of a record.
            var rr = r * 0.985, k = 0
            while (rr > r * 0.30) {
                ring(rr, 1.2, Qt.rgba(0, 0, 0, k % 11 === 0 ? 0.16 : 0.05))
                rr -= Math.max(r * 0.012, 2.2)
                k++
            }
            // The rim and the label ring round the middle.
            ring(r * 0.995, r * 0.02, Qt.rgba(0, 0, 0, 0.55))
            ring(r * 0.30, r * 0.012, Qt.rgba(0, 0, 0, 0.22))
            dot(r * 0.155, Qt.rgba(1, 1, 1, 0.10))
            ring(r * 0.155, r * 0.008, Qt.rgba(0, 0, 0, 0.35))
            // The spindle hole.
            dot(r * 0.045, "#0B0B0D")
            ring(r * 0.045, r * 0.006, Qt.rgba(1, 1, 1, 0.18))
            // Light falling on it from above (it doesn't turn with the disc): a sweep, clockwise from the right.
            var g = c.createConicalGradient(cx, cy, 0)
            var stops = [[0, 0], [0.10, 0.13], [0.20, 0], [0.60, 0], [0.70, 0.10], [0.80, 0], [1, 0]]
            for (var i = 0; i < stops.length; i++) g.addColorStop(1 - stops[i][0], Qt.rgba(1, 1, 1, stops[i][1]))
            dot(r, g)
            var shade = c.createRadialGradient(cx, cy, 0, cx, cy, r)
            shade.addColorStop(0, Qt.rgba(0, 0, 0, 0))
            shade.addColorStop(1, Qt.rgba(0, 0, 0, 0.18))
            dot(r, shade)
        }
    }
}
