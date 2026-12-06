import QtQuick

// A setting with a few choices: its name (and a line about it), the choice on the right; click for a glass menu.
Item {
    id: sc
    property string title: ""
    property string detail: ""
    property var value
    property var options: []           // [[value, label]]
    property bool divider: true
    signal picked(var v)
    width: parent ? parent.width : 500
    height: Math.max(52, words.height + 20)
    function label() { for (var i = 0; i < options.length; i++) if (options[i][0] === value) return options[i][1]; return value === undefined ? "" : String(value) }
    Rectangle { anchors { fill: parent; leftMargin: -8; rightMargin: -8 } radius: 12; color: Qt.rgba(1, 1, 1, press.containsMouse ? 0.05 : 0) }
    Column {
        id: words
        anchors { left: parent.left; right: choice.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
        Text { width: parent.width; text: sc.title; color: Theme.text; font.pixelSize: Theme.bodyLarge; elide: Text.ElideRight }
        Text { visible: sc.detail !== ""; width: parent.width; text: sc.detail; color: Theme.dim; font.pixelSize: Theme.bodySmall; wrapMode: Text.WordWrap }
    }
    Row {
        id: choice
        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
        spacing: 4
        Text { text: sc.label(); color: Theme.accent; font.pixelSize: Theme.bodyMedium; font.weight: Font.Medium; anchors.verticalCenter: parent.verticalCenter }
        Icon { name: "down"; size: 18; color: Theme.dim; anchors.verticalCenter: parent.verticalCenter }
    }
    Rectangle { visible: sc.divider; anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: Theme.alpha(Theme.dim, 0.12) }
    Press {
        id: press
        target: null
        onClicked: win.showMenu(choice, choice.width, choice.height + 6, sc.options.map(function(o) {
            return { text: o[1], chosen: o[0] === sc.value, action: function() { if (o[0] !== sc.value) sc.picked(o[0]) } }
        }), true)
    }
}
