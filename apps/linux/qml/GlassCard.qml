import QtQuick

// Glass lying on the page (a chip, a header button, a card): white at 7 % with the edge. As a lens (the chosen
// chip) it's brighter glass inside the glass: white at 16 %, a stronger edge. A little brighter under the mouse.
Rectangle {
    id: card
    property bool lens: false
    property bool hovered: false
    property real fill: lens ? 0.16 : (hovered ? 0.11 : 0.07)
    radius: height / 2
    color: Qt.rgba(1, 1, 1, fill)
    Behavior on fill { NumberAnimation { duration: 140 } }
    Edge { anchors.fill: parent; radius: card.radius; strength: card.lens ? 1.2 : 0.8 }
}
