import QtQuick
import Qt5Compat.GraphicalEffects

// The cover as the phone shows it: a record that turns while the song plays, with fine grooves, a spindle hole,
// light that stays put on the vinyl and the visualizer as a thin ring of ticks around it; or square, with the bars
// beneath. Click to switch.
Item {
    id: cv
    property string url: ""
    property bool playing: false
    property bool disc: true
    property var bands: []
    property var colors: [Theme.accent]
    signal toggle()
    readonly property real box: Math.min(width, height)
    readonly property color ringColor: colors.length ? colors[0] : Theme.accent
    onBandsChanged: if (disc) ring.requestPaint()
    onRingColorChanged: ring.requestPaint()

    Item {
        anchors.centerIn: parent
        width: cv.box
        height: cv.box
        visible: cv.disc
        // The visualizer: a thin ring just outside the record, its ticks reaching out with the music.
        Canvas {
            id: ring
            anchors.fill: parent
            onWidthChanged: requestPaint()
            onPaint: {
                var c = getContext("2d")
                c.reset()
                var size = Math.min(width, height), cx = width / 2, cy = height / 2
                if (size < 20) return
                var discR = size * 0.80 / 2, r = discR + size * 0.022, reach = size * 0.075
                var col = cv.ringColor
                c.strokeStyle = Qt.rgba(col.r, col.g, col.b, 0.55)
                c.lineWidth = 1.2
                c.beginPath()
                c.arc(cx, cy, r, 0, Math.PI * 2)
                c.stroke()
                var n = cv.bands.length
                if (!n) return
                var total = n * 3
                c.lineCap = "round"
                c.lineWidth = 1.6
                for (var i = 0; i < total; i++) {
                    // Mirrored, so the low notes sit at the top on both sides.
                    var k = Math.floor(i / total * 2 * n)
                    if (k >= n) k = 2 * n - 1 - k
                    k = Math.max(0, Math.min(n - 1, k))
                    var b = cv.bands[k]
                    var a = i / total * Math.PI * 2 - Math.PI / 2
                    var start = r + 3, len = 2 + b * reach
                    c.strokeStyle = Qt.rgba(col.r, col.g, col.b, 0.45 + 0.5 * b)
                    c.beginPath()
                    c.moveTo(cx + Math.cos(a) * start, cy + Math.sin(a) * start)
                    c.lineTo(cx + Math.cos(a) * (start + len), cy + Math.sin(a) * (start + len))
                    c.stroke()
                }
            }
        }
        Item {
            id: record
            anchors.centerIn: parent
            width: cv.box * 0.8
            height: width
            RectangularGlow { anchors.fill: parent; glowRadius: 18; spread: 0; color: Qt.rgba(0, 0, 0, 0.55); cornerRadius: width / 2 + glowRadius }
            Item {
                id: vinyl
                anchors.fill: parent
                NumberAnimation on rotation { from: 0; to: 360; duration: 8000; loops: Animation.Infinite; running: cv.disc && cv.visible; paused: running && !cv.playing }
                Rectangle { anchors.fill: parent; radius: width / 2; color: "#0E0E0E" }
                Cover { anchors.fill: parent; round: true; source: cv.url; decodeSize: Math.ceil(width * 1.5) }
                Canvas {
                    anchors.fill: parent
                    onWidthChanged: requestPaint()
                    onPaint: {
                        var c = getContext("2d")
                        c.reset()
                        var r = width / 2
                        if (r < 10) return
                        c.lineWidth = 1
                        c.strokeStyle = Qt.rgba(0, 0, 0, 0.07)
                        for (var g = 0.16; g < 0.99; g += 0.035) { c.beginPath(); c.arc(r, r, r * g, 0, Math.PI * 2); c.stroke() }
                        c.lineWidth = 3
                        c.strokeStyle = Qt.rgba(0, 0, 0, 0.55)
                        c.beginPath(); c.arc(r, r, r - 1.5, 0, Math.PI * 2); c.stroke()
                        c.lineWidth = 1
                        c.strokeStyle = Qt.rgba(0, 0, 0, 0.25)
                        c.beginPath(); c.arc(r, r, r * 0.11, 0, Math.PI * 2); c.stroke()
                        c.fillStyle = "#0B0B0B"
                        c.beginPath(); c.arc(r, r, r * 0.045, 0, Math.PI * 2); c.fill()
                    }
                }
            }
            // Light on the vinyl: it stays put while the record turns.
            ConicalGradient {
                anchors.fill: parent
                source: Rectangle { width: record.width; height: record.height; radius: width / 2 }
                gradient: Gradient {
                    GradientStop { position: 0.0; color: "transparent" }
                    GradientStop { position: 0.17; color: Qt.rgba(1, 1, 1, 0.10) }
                    GradientStop { position: 0.33; color: "transparent" }
                    GradientStop { position: 0.5; color: "transparent" }
                    GradientStop { position: 0.67; color: Qt.rgba(1, 1, 1, 0.07) }
                    GradientStop { position: 0.83; color: "transparent" }
                    GradientStop { position: 1.0; color: "transparent" }
                }
            }
        }
    }
    // Square, with the bars beneath.
    Column {
        anchors.centerIn: parent
        visible: !cv.disc
        spacing: 6
        Cover { width: cv.box - 42; height: width; source: cv.url; decodeSize: Math.ceil(width * 1.5); radius: Theme.cardRadius }
        Row {
            width: cv.box - 42
            height: 36
            Repeater {
                model: cv.bands.length
                Item {
                    width: (cv.box - 42) / Math.max(1, cv.bands.length)
                    height: 36
                    Rectangle {
                        anchors.bottom: parent.bottom
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: parent.width * 0.6
                        height: 3 + cv.bands[index] * 33
                        radius: width / 2
                        color: cv.ringColor
                    }
                }
            }
        }
    }
    MouseArea {
        anchors.centerIn: parent
        width: cv.box * 0.82
        height: width
        cursorShape: Qt.PointingHandCursor
        onClicked: cv.toggle()
    }
}
