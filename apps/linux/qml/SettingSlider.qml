import QtQuick

// A setting on a slider: its name and value above the glass slider, told to the core when let go.
Column {
    id: ss
    property string title: ""
    property real value: 0
    property real from: 0
    property real to: 1
    property real stepSize: 0
    property var label: null           // function(v) → words
    signal done(real v)
    width: parent ? parent.width : 500
    topPadding: 10
    bottomPadding: 6
    Item {
        width: parent.width
        height: 22
        Text { text: ss.title; color: Theme.text; font.pixelSize: Theme.bodyLarge }
        Text { anchors.right: parent.right; text: ss.label ? ss.label(slider.shown) : slider.shown.toFixed(1); color: Theme.accent; font.pixelSize: Theme.bodyMedium; font.weight: Font.Medium }
    }
    GlassSlider {
        id: slider
        width: parent.width
        from: ss.from
        to: ss.to
        stepSize: ss.stepSize
        value: ss.value
        onReleased: function(v) { ss.done(v) }
    }
}
