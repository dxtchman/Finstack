import QtQuick
import Qt5Compat.GraphicalEffects

// The Glass theme's backdrop under every screen: near black with a wash of colour from the top and a glow from the
// top left and the bottom right (Jellyfin's purple and blue by default); Midnight is black. Now playing: the song's
// cover, large, blurred and dimmed.
Item {
    id: bd
    property string kind: Theme.backdrop
    property string cover: ""
    readonly property var spec: Theme.backdropOf(kind)
    readonly property bool coverMode: kind === "nowplaying" && cover !== ""

    Rectangle { anchors.fill: parent; color: Theme.base }
    Rectangle {
        anchors.fill: parent
        visible: !bd.coverMode
        gradient: Gradient {
            GradientStop { position: 0; color: bd.spec.top }
            GradientStop { position: 0.333; color: "#0A0812" }
            GradientStop { position: 0.667; color: "#06060B" }
            GradientStop { position: 1; color: bd.spec.bottom }
        }
    }
    RadialGradient {
        anchors.fill: parent
        visible: !bd.coverMode && bd.spec.glow1 !== ""
        horizontalOffset: -0.35 * width
        verticalOffset: -0.52 * height
        horizontalRadius: 1.1 * width
        verticalRadius: 1.1 * width
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.alpha(bd.spec.glow1 || "#000000", 0.16) }
            GradientStop { position: 1; color: Theme.alpha(bd.spec.glow1 || "#000000", 0) }
        }
    }
    RadialGradient {
        anchors.fill: parent
        visible: !bd.coverMode && bd.spec.glow2 !== ""
        horizontalOffset: 0.4 * width
        verticalOffset: 0.52 * height
        horizontalRadius: 1.1 * width
        verticalRadius: 1.1 * width
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.alpha(bd.spec.glow2 || "#000000", 0.12) }
            GradientStop { position: 1; color: Theme.alpha(bd.spec.glow2 || "#000000", 0) }
        }
    }
    // Now playing: the cover, 1.6 times the size, blurred, under black.
    Item {
        anchors.fill: parent
        visible: bd.coverMode
        clip: true
        Image {
            id: art
            anchors.centerIn: parent
            width: parent.width * 1.6
            height: parent.height * 1.6
            source: bd.coverMode ? bd.cover : ""
            fillMode: Image.PreserveAspectCrop
            sourceSize.width: 80
            asynchronous: true
            visible: false
        }
        FastBlur { anchors.fill: art; source: art; radius: 64 }
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0; color: Qt.rgba(0, 0, 0, 0.45) }
                GradientStop { position: 1; color: Qt.rgba(0, 0, 0, 0.75) }
            }
        }
    }
}
