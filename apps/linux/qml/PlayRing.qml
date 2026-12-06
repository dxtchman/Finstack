import QtQuick

// Sonicwave's waves round the play button: a solid circle right against it, its outer edge swirling and breathing
// with the music (the bass swells it, the mids and highs ripple it), in the song's colours. button: the button's
// size, centred in this. Repainted with every reading of the music (frame).
Canvas {
    id: ring
    property real button: 80
    property var palette: [Theme.accent]
    property var levels: []
    property real bass: 0
    property int frame: 0
    onFrameChanged: requestPaint()

    function lv(i) { return levels.length > i ? (levels[i] || 0) : 0 }
    onPaint: {
        var c = getContext("2d")
        c.reset()
        if (!palette.length) return
        var t = (Date.now() / 1000) % 1000
        var low = bass
        var mid = (lv(4) + lv(5) + lv(6) + lv(7) + lv(8)) / 5
        var high = (lv(12) + lv(14) + lv(16) + lv(18)) / 4
        var cx = width / 2, cy = height / 2
        var base = button / 2 * (1 + 0.05 * low)
        var loop = palette.slice()
        for (var p = palette.length - 2; p >= 0; p--) loop.push(palette[p])
        if (loop.length === 1) loop.push(loop[0])
        var sweep = c.createConicalGradient(cx, cy, 0)
        for (var s = 0; s < loop.length; s++) sweep.addColorStop(1 - s / (loop.length - 1), loop[s])
        function blob(extra, depth, phase) {
            c.beginPath()
            var n = 120
            for (var i = 0; i <= n; i++) {
                var a = i * 2 * Math.PI / n
                var w = 0.55 * Math.sin(3 * a + t * 1.3 + phase) * (0.35 + low) +
                        0.30 * Math.sin(5 * a - t * 1.9 + phase * 1.7) * (0.25 + mid) +
                        0.15 * Math.sin(8 * a + t * 2.6) * high
                // Only outwards: the edge never comes in closer than the circle round the button.
                var r = base + extra + depth * (0.5 + 0.5 * Math.max(-1, Math.min(1, w)))
                var x = cx + Math.cos(a) * r, y = cy + Math.sin(a) * r
                if (i === 0) c.moveTo(x, y); else c.lineTo(x, y)
            }
            c.closePath()
        }
        c.fillStyle = sweep
        blob(1.5, 6 * (0.5 + 0.5 * mid + 0.3 * low), 2.1)
        c.globalAlpha = 0.16 + 0.24 * mid
        c.fill()
        blob(1, 3.5 * (0.5 + 0.6 * low), 0)
        c.globalAlpha = 0.34 + 0.36 * low
        c.fill()
        c.globalAlpha = 0.75
        c.strokeStyle = sweep
        c.lineWidth = 2
        c.beginPath()
        c.arc(cx, cy, base + 1, 0, Math.PI * 2)
        c.stroke()
    }
}
