import QtQuick

// One of the icons in Theme.icons, drawn from its outline at any size and colour.
Canvas {
    id: icon
    property string name: ""
    property color color: Theme.text
    property real size: 24
    width: size
    height: size
    onNameChanged: requestPaint()
    onColorChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()
    onPaint: {
        var c = getContext("2d")
        c.reset()
        var d = Theme.icons[icon.name]
        if (!d || width <= 0 || height <= 0) return
        c.scale(width / 24, height / 24)
        c.path = d
        // Icons with holes cut out of them (the DJ Deck's) are filled even-odd.
        c.fillRule = icon.name === "djdeck" ? Qt.OddEvenFill : Qt.WindingFill
        c.fillStyle = icon.color
        c.fill()
    }
}
