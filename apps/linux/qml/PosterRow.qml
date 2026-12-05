import QtQuick

// A row of posters with its title, scrolled sideways.
Column {
    id: row
    property string title: ""
    property var items: []
    property bool wide: false
    signal picked(var item)
    spacing: 10
    width: parent ? parent.width : 800
    Text { text: row.title; color: Theme.text; font.pixelSize: 19; font.weight: Font.Bold }
    ListView {
        width: parent.width
        height: (row.wide ? 260 * 9 / 16 : 225) + 48
        orientation: ListView.Horizontal
        spacing: 14
        clip: true
        model: row.items
        delegate: Poster { item: modelData; wide: row.wide; onClicked: row.picked(modelData) }
    }
}
