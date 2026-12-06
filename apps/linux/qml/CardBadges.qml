import QtQuick

// What a film or show card shows over its picture: how far through (a 3 px line along the bottom) and a tick when
// watched, or a show's unwatched episodes as a number.
Item {
    id: badges
    property var item: null
    property bool marks: true          // the tick or the episode count (wide cards show only the progress)
    anchors.fill: parent
    readonly property var user: Theme.userData(item)
    readonly property real progress: Theme.progress(item)
    Rectangle {
        visible: badges.progress > 0
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 3
        color: Qt.rgba(0, 0, 0, 0.45)
        Rectangle { height: parent.height; width: parent.width * badges.progress; color: Theme.accent }
    }
    Rectangle {
        visible: badges.marks && badges.user.played === true
        anchors { right: parent.right; top: parent.top; margins: 6 }
        width: 22
        height: 22
        radius: 11
        color: Theme.accent
        Icon { anchors.centerIn: parent; name: "check"; size: 14; color: Theme.accentInk }
    }
    Rectangle {
        visible: badges.marks && badges.user.played !== true && badges.user.unplayedCount > 0
        anchors { right: parent.right; top: parent.top; margins: 6 }
        width: Math.max(22, count.implicitWidth + 14)
        height: 20
        radius: 10
        color: Theme.accent
        Text { id: count; anchors.centerIn: parent; text: badges.user.unplayedCount || ""; color: Theme.accentInk; font.pixelSize: 11; font.weight: Font.Bold }
    }
}
