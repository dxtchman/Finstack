import QtQuick

// A line of words that goes somewhere when clicked (underlined under the mouse).
Text {
    id: lt
    property bool link: true
    property int size: Theme.bodyMedium
    signal clicked()
    horizontalAlignment: Text.AlignHCenter
    font.pixelSize: size
    elide: Text.ElideRight
    font.underline: link && hover.hovered
    HoverHandler { id: hover; cursorShape: lt.link ? Qt.PointingHandCursor : Qt.ArrowCursor }
    TapHandler { enabled: lt.link; onTapped: lt.clicked() }
}
