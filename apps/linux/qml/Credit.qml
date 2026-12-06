import QtQuick

// A small "Directed by  Name" line; nothing when there's no value.
Row {
    property string label: ""
    property string value: ""
    visible: value !== ""
    topPadding: 4
    spacing: 8
    Text { text: parent.label; color: Theme.dim; font.pixelSize: Theme.bodySmall }
    Text { text: parent.value; color: Theme.text; font.pixelSize: Theme.bodySmall; width: Math.min(implicitWidth, 760); elide: Text.ElideRight }
}
