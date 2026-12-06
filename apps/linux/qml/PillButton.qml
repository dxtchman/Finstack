import QtQuick

// A capsule button with an icon and words. "primary": white with black words (Play); "glass": a glass card
// (Shuffle); "clear": white at 18 % with a light border (the spotlight's More); "text": just the words.
Item {
    id: b
    property string text: ""
    property string icon: ""
    property string kind: "primary"
    property bool busy: false
    property real pad: 20
    property int fontSize: Theme.labelLarge
    signal clicked()
    implicitWidth: row.width + pad * 2
    implicitHeight: 40
    width: implicitWidth
    height: implicitHeight
    opacity: enabled ? 1 : 0.4
    readonly property color ink: kind === "primary" ? "#111111" : Theme.text

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        visible: b.kind === "primary"
        color: press.containsMouse ? "#FFFFFF" : Theme.text
        Behavior on color { ColorAnimation { duration: 120 } }
    }
    GlassCard { anchors.fill: parent; visible: b.kind === "glass"; hovered: press.containsMouse }
    Rectangle {
        anchors.fill: parent
        radius: height / 2
        visible: b.kind === "clear"
        color: Qt.rgba(1, 1, 1, press.containsMouse ? 0.26 : 0.18)
        border.width: 1
        border.color: Qt.rgba(1, 1, 1, 0.25)
        Behavior on color { ColorAnimation { duration: 120 } }
    }
    Rectangle {
        anchors.fill: parent
        radius: height / 2
        visible: b.kind === "text"
        color: Qt.rgba(1, 1, 1, press.containsMouse ? 0.08 : 0)
        Behavior on color { ColorAnimation { duration: 120 } }
    }
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 6
        Item {
            visible: b.icon !== "" || b.busy
            width: 20
            height: 20
            anchors.verticalCenter: parent.verticalCenter
            Icon { anchors.centerIn: parent; visible: !b.busy; name: b.icon; size: 20; color: b.ink }
            Spinner { anchors.centerIn: parent; visible: b.busy; size: 16; color: b.ink }
        }
        Text {
            visible: b.text !== ""
            text: b.text
            color: b.ink
            font.pixelSize: b.fontSize
            font.weight: b.kind === "text" ? Font.Medium : Font.DemiBold
            anchors.verticalCenter: parent.verticalCenter
        }
    }
    Press { id: press; onClicked: b.clicked() }
}
