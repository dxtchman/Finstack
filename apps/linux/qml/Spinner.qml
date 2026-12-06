import QtQuick

// Something loading: a turning arc, as the phone's progress circle.
Item {
    id: spin
    property real size: 22
    property color color: Theme.accent
    property real stroke: 2
    width: size
    height: size
    Canvas {
        id: arc
        anchors.fill: parent
        onPaint: {
            var c = getContext("2d")
            c.reset()
            c.lineWidth = spin.stroke
            c.lineCap = "round"
            c.strokeStyle = spin.color
            c.beginPath()
            c.arc(width / 2, height / 2, width / 2 - spin.stroke, 0, Math.PI * 1.5)
            c.stroke()
        }
        RotationAnimator on rotation { from: 0; to: 360; duration: 900; loops: Animation.Infinite; running: spin.visible }
    }
}
