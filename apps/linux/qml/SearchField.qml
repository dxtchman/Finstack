import QtQuick
import QtQuick.Controls

// The search box at the top of a tab: a glass capsule with a search icon, a clear × when there's text; brighter
// with a white rim while typing.
Item {
    id: sf
    property alias text: input.text
    property string placeholder: ""
    property alias field: input
    signal accepted()
    implicitHeight: 50
    function focusSearch() { input.forceActiveFocus(); input.selectAll() }
    function clear() { input.text = "" }

    Rectangle {
        anchors.fill: parent
        radius: 22
        color: Qt.rgba(1, 1, 1, input.activeFocus ? 0.09 : (hover.containsMouse ? 0.075 : 0.06))
        border.width: input.activeFocus ? 1.5 : 1
        border.color: input.activeFocus ? Theme.accent : Qt.rgba(1, 1, 1, 0.14)
        Behavior on color { ColorAnimation { duration: 140 } }
    }
    Edge { anchors.fill: parent; radius: 22; strength: 0.5 }
    MouseArea { id: hover; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.IBeamCursor; onClicked: input.forceActiveFocus() }
    Icon { id: glass; x: 16; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 22; color: Theme.dim }
    TextField {
        id: input
        anchors { left: glass.right; leftMargin: 10; right: clearButton.visible ? clearButton.left : parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
        placeholderText: sf.placeholder
        placeholderTextColor: Theme.dim
        color: Theme.text
        selectionColor: Qt.rgba(1, 1, 1, 0.3)
        selectedTextColor: Theme.text
        font.pixelSize: Theme.bodyLarge
        background: Item {}
        leftPadding: 0
        rightPadding: 0
        verticalAlignment: TextInput.AlignVCenter
        onAccepted: sf.accepted()
        Keys.onEscapePressed: function(e) { if (input.text !== "") { input.text = ""; e.accepted = true } else e.accepted = false }
    }
    Item {
        id: clearButton
        visible: input.text !== ""
        width: 40
        height: 40
        anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter }
        Icon { anchors.centerIn: parent; name: "close"; size: 20; color: clearPress.containsMouse ? Theme.text : Theme.dim }
        Press { id: clearPress; onClicked: { input.text = ""; input.forceActiveFocus() } }
    }
}
