import QtQuick

// One of a tab's sections: made the first time it's chosen, then kept (it stays where it was scrolled to); it
// fades in when chosen.
Loader {
    property bool chosen: false
    anchors.fill: parent
    active: chosen || item !== null
    visible: opacity > 0.01
    opacity: chosen ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 180 } }
}
