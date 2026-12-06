import QtQuick
import Qt5Compat.GraphicalEffects

// A picture with rounded corners (or round), and an icon on the surface colour while it loads or when there's
// none. Anything put inside it (a progress line, a badge) is clipped to the same shape.
Item {
    id: cover
    property string source: ""
    property real radius: width < 80 ? 6 : Theme.cardRadius
    property bool round: false
    property string placeholder: "music"
    property int fillMode: Image.PreserveAspectCrop
    // Decoded at twice the size shown, in steps (a small change of size doesn't load the picture again).
    property int decodeSize: Math.max(128, Math.ceil(Math.max(width, height) * 2 / 128) * 128)
    readonly property bool ready: img.status === Image.Ready
    readonly property real corner: round ? Math.min(width, height) / 2 : radius
    default property alias overlay: shape.data

    Item {
        id: shape
        anchors.fill: parent
        layer.enabled: cover.corner > 0
        layer.effect: OpacityMask {
            maskSource: Rectangle { width: cover.width; height: cover.height; radius: cover.corner }
        }
        Rectangle {
            anchors.fill: parent
            color: Theme.surfaceHigh
            visible: !cover.ready || img.paintedWidth < width - 1 || img.paintedHeight < height - 1
            Icon {
                anchors.centerIn: parent
                visible: !cover.ready
                name: cover.placeholder
                size: Math.max(12, Math.min(parent.width, parent.height) * 0.36)
                color: Theme.alpha(Theme.dim, 0.8)
            }
        }
        Image {
            id: img
            anchors.fill: parent
            source: cover.source
            fillMode: cover.fillMode
            asynchronous: true
            sourceSize.width: cover.fillMode === Image.PreserveAspectCrop ? cover.decodeSize : -1
            smooth: true
            mipmap: true
            opacity: cover.ready ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 220 } }
        }
    }
}
