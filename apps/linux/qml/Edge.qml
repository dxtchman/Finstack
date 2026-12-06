import QtQuick

// The glass's edge, drawn over a panel: a sheen lying on the top (white at the top, a hint of shade at the bottom)
// and a 1 px rim, bright where the light falls from the top left and on the far side, faint between.
Item {
    id: edge
    property real radius: 0
    property real strength: 1
    Rectangle {
        anchors.fill: parent
        radius: edge.radius
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.rgba(1, 1, 1, Math.min(1, 0.10 * edge.strength)) }
            GradientStop { position: 0.45; color: Qt.rgba(1, 1, 1, Math.min(1, 0.015 * edge.strength)) }
            GradientStop { position: 1; color: Qt.rgba(0, 0, 0, Math.min(1, 0.06 * edge.strength)) }
        }
    }
    Canvas {
        id: rim
        anchors.fill: parent
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        Connections { target: edge; function onRadiusChanged() { rim.requestPaint() } function onStrengthChanged() { rim.requestPaint() } }
        onPaint: {
            var c = getContext("2d")
            c.reset()
            var w = width, h = height
            if (w < 2 || h < 2) return
            var s = edge.strength, a = -Math.PI * 0.75, cx = w / 2, cy = h / 2, r = Math.max(w, h) / 2
            var g = c.createLinearGradient(cx + Math.cos(a) * r, cy + Math.sin(a) * r, cx - Math.cos(a) * r, cy - Math.sin(a) * r)
            g.addColorStop(0, Qt.rgba(1, 1, 1, Math.min(1, 0.60 * s)))
            g.addColorStop(0.28, Qt.rgba(1, 1, 1, Math.min(1, 0.10 * s)))
            g.addColorStop(0.72, Qt.rgba(1, 1, 1, Math.min(1, 0.06 * s)))
            g.addColorStop(1, Qt.rgba(1, 1, 1, Math.min(1, 0.30 * s)))
            var rr = Math.max(0, Math.min(edge.radius, w / 2, h / 2) - 0.5)
            c.beginPath()
            c.roundedRect(0.5, 0.5, w - 1, h - 1, rr, rr)
            c.lineWidth = 1
            c.strokeStyle = g
            c.stroke()
        }
    }
}
