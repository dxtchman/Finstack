import QtQuick

// Sonicwave's cover visualizer: bars all the way round the record (round) or the square cover, pushing out from
// behind it with the music, and a glow in the song's colours that swells on the beat. side: the cover's size, centred
// in this. Repainted with every reading of the music (frame).
Canvas {
    id: viz
    property real side: 100
    property bool round: true
    property real corner: 18
    property var palette: [Theme.accent]
    property var levels: []
    property real bass: 0
    property int frame: 0
    onFrameChanged: requestPaint()
    onRoundChanged: requestPaint()
    onSideChanged: requestPaint()
    onPaletteChanged: requestPaint()

    // The colours there and back, for something that goes all the way round.
    function loopOf(p) {
        if (p.length === 1) return [p[0], p[0]]
        var out = p.slice()
        for (var i = p.length - 2; i >= 0; i--) out.push(p[i])
        return out
    }
    function along(stops, f) {
        if (stops.length === 1) return stops[0]
        var x = Math.max(0, Math.min(1, f)) * (stops.length - 1), i = Math.min(stops.length - 2, Math.floor(x)), t = x - i
        var a = stops[i], b = stops[i + 1]
        return Qt.rgba(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, 1)
    }
    function rgba(col, alpha) { return Qt.rgba(col.r, col.g, col.b, alpha) }
    function level(band) { var n = viz.levels.length; return n ? Math.min(1, Math.sqrt(Math.max(0, viz.levels[Math.max(0, Math.min(n - 1, band))] || 0))) : 0 }

    onPaint: {
        var c = getContext("2d")
        c.reset()
        if (side < 20 || !palette.length) return
        var loop = loopOf(palette)
        var cx = width / 2, cy = height / 2
        var bands = 24
        // The glow, the song's colours running round it, swelling with the bass.
        var glow = 2 + 9 * bass
        var sweep = c.createConicalGradient(cx, cy, 0)
        var stops = loop.concat(loop.slice(1))
        for (var s = 0; s < stops.length; s++) sweep.addColorStop(1 - s / (stops.length - 1), stops[s])
        c.globalAlpha = 0.12 + 0.40 * bass
        c.lineWidth = glow
        c.strokeStyle = sweep
        c.beginPath()
        if (round) {
            c.arc(cx, cy, side / 2 + glow / 2, 0, Math.PI * 2)
        } else {
            var g = glow / 2, l = cx - side / 2 - g, t = cy - side / 2 - g, w = side + glow, r = corner + g
            c.roundedRect(l, t, w, w, r, r)
        }
        c.stroke()
        c.globalAlpha = 1
        c.lineCap = "round"
        // Each bar starts under the cover (drawn over them), so it pushes out from behind it.
        var under = 8, gap = 2, maxLen = 15
        var total, stroke, k, lv, out, col, from, to, m, band
        if (round) {
            var rad = side / 2
            total = 96
            stroke = (2 * Math.PI * rad / total) * 0.5
            for (k = 0; k < total; k++) {
                var a = k / total * 2 * Math.PI - Math.PI / 2
                // The spectrum mirrored all the way round so it joins up at the top; quiet parts lifted.
                m = Math.floor(k * bands * 2 / total)
                band = m < bands ? m : 2 * bands - 1 - m
                lv = level(band)
                out = gap + 1.5 + maxLen * lv
                from = [cx + Math.cos(a) * (rad - under), cy + Math.sin(a) * (rad - under)]
                to = [cx + Math.cos(a) * (rad + out), cy + Math.sin(a) * (rad + out)]
                // Round the ring through the song's colours and back, twice.
                col = along(loop, (k * 2 / total) % 1)
                bar(c, from, to, col, lv, stroke)
            }
        } else {
            var left = cx - side / 2, top = cy - side / 2
            var inset = Math.max(corner, 18)
            var per = 18
            total = per * 4
            stroke = (side - 2 * inset) / per * 0.5
            for (k = 0; k < total; k++) {
                var edge = Math.floor(k / per), i = k % per
                var at = inset + (i + 0.5) / per * (side - 2 * inset)
                m = Math.floor(k * bands * 2 / total)
                band = m < bands ? m : 2 * bands - 1 - m
                lv = level(band)
                out = gap + 1.5 + maxLen * lv
                if (edge === 0) { from = [left + at, top + under]; to = [left + at, top - out] }
                else if (edge === 1) { from = [left + side - under, top + at]; to = [left + side + out, top + at] }
                else if (edge === 2) { from = [left + side - at, top + side - under]; to = [left + side - at, top + side + out] }
                else { from = [left + under, top + side - at]; to = [left - out, top + side - at] }
                col = along(loop, (k + 0.5) / total)
                bar(c, from, to, col, lv, stroke)
            }
        }
    }
    // One bar: a soft wide glow under it when loud, then the bar, lighter the louder it is.
    function bar(c, from, to, col, lv, stroke) {
        if (lv > 0.55) {
            c.strokeStyle = rgba(col, 0.22 * lv)
            c.lineWidth = stroke * 2.4
            c.beginPath(); c.moveTo(from[0], from[1]); c.lineTo(to[0], to[1]); c.stroke()
        }
        var k = 0.25 * lv
        c.strokeStyle = Qt.rgba(col.r + (1 - col.r) * k, col.g + (1 - col.g) * k, col.b + (1 - col.b) * k, 0.45 + 0.55 * lv)
        c.lineWidth = stroke
        c.beginPath(); c.moveTo(from[0], from[1]); c.lineTo(to[0], to[1]); c.stroke()
    }
}
