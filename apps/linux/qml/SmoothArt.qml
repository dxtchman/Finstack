import QtQuick

// A song's cover that changes smoothly when the song does (Sonicwave's): the old cover stays until the new one has
// loaded (a moment at most), then fades into it, so a skip never shows an empty disc or a hard cut.
Item {
    id: art
    property string url: ""
    property real radius: 0
    property bool round: false
    property bool showB: false
    property string a: ""
    property string b: ""
    Component.onCompleted: a = url
    onUrlChanged: {
        if (url === (showB ? b : a)) return
        wait.restart()
        if (showB) a = url; else b = url
        if ((showB ? coverA : coverB).ready) swap()  // already loaded
    }
    function swap() { wait.stop(); showB = !showB }
    // At most 1.2 s for the new picture; then it shows anyway.
    Timer { id: wait; interval: 1200; onTriggered: art.swap() }
    Cover {
        id: coverA
        anchors.fill: parent
        source: art.a
        radius: art.radius
        round: art.round
        opacity: art.showB ? 0 : 1
        Behavior on opacity { NumberAnimation { duration: 350 } }
        onReadyChanged: if (ready && art.showB && wait.running && source === art.url) art.swap()
    }
    Cover {
        id: coverB
        anchors.fill: parent
        source: art.b
        radius: art.radius
        round: art.round
        opacity: art.showB ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 350 } }
        onReadyChanged: if (ready && !art.showB && wait.running && source === art.url) art.swap()
    }
}
