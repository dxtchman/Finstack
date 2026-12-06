import QtQuick
import QtQuick.Controls

// A one-line text box in a glass capsule: a light border, white while typing.
TextField {
    id: f
    implicitHeight: 44
    color: Theme.text
    placeholderTextColor: Theme.dim
    selectionColor: Qt.rgba(1, 1, 1, 0.3)
    selectedTextColor: Theme.text
    font.pixelSize: Theme.bodyMedium
    leftPadding: 18
    rightPadding: 18
    verticalAlignment: TextInput.AlignVCenter
    background: Rectangle {
        radius: height / 2
        color: Qt.rgba(1, 1, 1, f.activeFocus ? 0.09 : 0.05)
        border.width: f.activeFocus ? 1.5 : 1
        border.color: f.activeFocus ? Theme.accent : Theme.alpha(Theme.dim, 0.4)
        Behavior on color { ColorAnimation { duration: 140 } }
    }
}
