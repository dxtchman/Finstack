import QtQuick

// A page's top: a round glass button to go back and the page's title, bold, over the backdrop.
Item {
    id: bar
    property string title: ""
    property bool showTitle: true
    default property alias actions: actionRow.data
    signal back()
    height: 64
    HeaderButton {
        id: backButton
        x: 16
        y: 12
        size: 40
        iconSize: 22
        icon: "back"
        tip: "Back"
        onClicked: bar.back()
    }
    Text {
        visible: bar.showTitle
        anchors { left: backButton.right; leftMargin: 14; right: actionRow.left; rightMargin: 12; verticalCenter: backButton.verticalCenter }
        text: bar.title
        color: Theme.text
        font.pixelSize: Theme.titleLarge
        font.weight: Font.Bold
        elide: Text.ElideRight
    }
    Row {
        id: actionRow
        anchors { right: parent.right; rightMargin: 16; verticalCenter: backButton.verticalCenter }
        spacing: 8
    }
}
