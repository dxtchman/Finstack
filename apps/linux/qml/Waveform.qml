import QtQuick

// The seek bar drawn as the song's waveform, moving with the music (Sonicwave's): bars already shaped by the core
// (music.waveform "shaped"). Played bars sweep through the song's colours along the bar, what's still to come is grey.
// While playing, the bars ripple gently and the ones around the playhead pulse with the music (bass in the middle,
// highs toward the edges) with a soft glow. During a blend, the old song's waveform (from) slides away to the left
// as the new one comes in from the right (morph 0 to 1). While you drag (playedFrac: where the song really is), the
// stretch between there and your finger turns white, with a line at your finger. Click or drag to seek.
Canvas {
    id: wf
    property var bars: []
    property real fraction: 0
    property real playedFrac: -1        // where the song is while dragging, else -1
    property bool moving: false
    property var from: null
    property real morph: 1
    property var palette: [Theme.accent]
    property var levels: []
    property real bass: 0
    property int frame: 0
    signal drag(real f)
    signal dropped(real f)

    // A new song: its bars grow out of the last song's shape instead of jumping.
    property var lastShape: null
    property var fromShape: null
    property real grow: 1
    onBarsChanged: {
        var before = lastShape
        lastShape = bars
        if (before && before !== bars && before.length === bars.length && !from) {
            fromShape = before
            growIn.restart()
        }
        requestPaint()
    }
    NumberAnimation { id: growIn; target: wf; property: "grow"; from: 0; to: 1; duration: 450; onFinished: wf.fromShape = null }
    onGrowChanged: requestPaint()
    onFrameChanged: requestPaint()
    onFractionChanged: requestPaint()
    onPlayedFracChanged: requestPaint()
    onMorphChanged: requestPaint()
    onPaletteChanged: requestPaint()
    onWidthChanged: requestPaint()

    function along(f) {
        var p = palette
        if (p.length === 1) return p[0]
        var x = Math.max(0, Math.min(1, f)) * (p.length - 1), i = Math.min(p.length - 2, Math.floor(x)), t = x - i
        var a = p[i], b = p[i + 1]
        return Qt.rgba(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, 1)
    }
    function mixRgba(a, b, t, alpha) { return Qt.rgba(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, alpha) }
    function lv(i) { return levels.length > i ? (levels[i] || 0) : 0 }

    onPaint: {
        var c = getContext("2d")
        c.reset()
        if (!bars || !bars.length || width < 10) return
        var t = (Date.now() / 1000) % 1000
        var mid = height / 2
        var white = Qt.rgba(1, 1, 1, 1)
        var played = c.createLinearGradient(0, 0, width, 0)
        for (var s = 0; s < palette.length; s++) played.addColorStop(palette.length === 1 ? s : s / (palette.length - 1), palette[s])
        if (palette.length === 1) played.addColorStop(1, palette[0])
        var c2 = palette[palette.length - 1]
        var dragging = playedFrac >= 0
        var bands = 24
        // Blend: the old waveform moves out to the left while the new one slides in behind it.
        var p = from && morph < 1 ? morph * morph * (3 - 2 * morph) : 1
        c.lineCap = "round"

        function line(x, top, bottom, w, style, alpha) {
            c.globalAlpha = alpha
            c.strokeStyle = style
            c.lineWidth = w
            c.beginPath(); c.moveTo(x, top); c.lineTo(x, bottom); c.stroke()
        }
        function drawWave(arr, shiftX, fade, isNew, headFrac) {
            var n = arr.length
            if (!n) return
            var w = width / n
            var head = Math.floor(headFrac * n)
            var zone = Math.max(8, Math.floor(n * 0.22))
            var headX = shiftX + headFrac * width
            // Bars stay under 82% of the height, so the playhead line is always the tallest thing here.
            var maxH = height * 0.82
            // Past the playhead, the colour fades into grey over a short stretch.
            var fadeW = width * 0.06
            for (var i = 0; i < n; i++) {
                var x = shiftX + i * w + w / 2
                if (x < -w || x > width + w) continue
                var f = (i + 0.5) / n
                var fs = wf.fromShape
                var h = (isNew && fs && fs.length === n && wf.grow < 1 ? fs[i] + (arr[i] - fs[i]) * wf.grow : arr[i]) * height
                var glow = 0
                if (wf.moving) {
                    // A wave travelling along the bars, every bar breathing with the bass…
                    h *= 1 + 0.09 * Math.sin(i * 0.33 - t * 3.6) + 0.16 * wf.bass
                    // …and the bars around the playhead jumping with the music.
                    if (!dragging) {
                        var d = Math.abs(i - head)
                        if (d < zone) {
                            var near = 1 - d / zone
                            var level = lv(Math.max(0, Math.min(bands - 1, Math.floor(d * bands / zone)))) * near
                            h *= 1 + 2.2 * level
                            glow = level
                        }
                    }
                }
                var lift = dragging ? 1 + 0.35 * Math.max(0, Math.min(1, 1 - Math.abs(f - wf.fraction) * n / 3)) : 1
                var hh = Math.max(w * 0.6, Math.min(maxH, h * lift))
                var top = mid - hh / 2, bottom = mid + hh / 2
                // A bar counts as played once the playhead reaches its left edge, so the colour meets the line.
                var isPlayed = isNew ? (x - w / 2) <= headX : true
                var col = wf.along(x / width)
                if (glow > 0.12 && isPlayed && isNew) line(x, top, bottom, w * 1.8, col, Math.min(0.25, 0.3 * glow * fade))
                if (!isNew) line(x, top, bottom, w * 0.62, c2, 0.55 * fade)
                else if (dragging && f > Math.min(wf.playedFrac, wf.fraction) && f <= Math.max(wf.playedFrac, wf.fraction)) line(x, top, bottom, w * 0.62, white, fade)
                else if (isPlayed) line(x, top, bottom, w * 0.62, played, fade)
                else {
                    // What's still to come: grey with a hint of the song's colours.
                    var restA = 0.24
                    if (!dragging && x - headX < fadeW) {
                        var kk = Math.max(0, Math.min(1, (x - headX) / fadeW)), k2 = kk * kk
                        var rest = wf.mixRgba(white, col, 0.3, 1)
                        line(x, top, bottom, w * 0.62, wf.mixRgba(col, rest, k2, 1), (0.85 + (restA - 0.85) * k2) * fade)
                    } else {
                        line(x, top, bottom, w * 0.62, wf.mixRgba(white, col, 0.3, 1), restA * fade)
                    }
                }
            }
        }
        var newShift = p < 1 && from ? (1 - p) * width : 0
        if (p < 1 && from) {
            // The old song (near its end) slides off to the left as the new one comes in from the right.
            drawWave(from, -p * width, 1 - p, false, 0.97)
            drawWave(bars, newShift, 0.35 + 0.65 * p, true, fraction)
        } else {
            drawWave(bars, 0, 1, true, fraction)
        }
        // A light sheen toward the tips of the bars (only over them).
        c.globalAlpha = 1
        c.globalCompositeOperation = "source-atop"
        var sheen = c.createLinearGradient(0, 0, 0, height)
        sheen.addColorStop(0, Qt.rgba(1, 1, 1, 0.40))
        sheen.addColorStop(0.5, Qt.rgba(1, 1, 1, 0))
        sheen.addColorStop(1, Qt.rgba(1, 1, 1, 0.40))
        c.fillStyle = sheen
        c.fillRect(0, 0, width, height)
        c.globalCompositeOperation = "source-over"
        if (dragging) {
            line(fraction * width, 0, height, 2, white, 1)
        } else {
            // The playhead: a light line where the song is, taller than every bar, riding in with the new song.
            line(newShift + fraction * width, 1, height - 1, 2, "#D9DBE3", 0.85 + 0.15 * bass)
        }
    }
    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        preventStealing: true
        function at(x) { return Math.max(0, Math.min(1, x / wf.width)) }
        onPressed: function(m) { wf.drag(at(m.x)) }
        onPositionChanged: function(m) { if (pressed) wf.drag(at(m.x)) }
        onReleased: function(m) { wf.dropped(at(m.x)) }
    }
}
