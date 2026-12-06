import QtQuick

// Play (a white capsule), Shuffle (a capsule of glass) and, when given, Add to queue (a round of glass).
Row {
    id: ps
    property bool showQueue: false
    signal play()
    signal shuffle()
    signal queue()
    spacing: 10
    PillButton { icon: "play"; text: "Play"; onClicked: ps.play() }
    PillButton { kind: "glass"; icon: "shuffle"; text: "Shuffle"; pad: 18; onClicked: ps.shuffle() }
    HeaderButton { visible: ps.showQueue; size: 40; iconSize: 20; icon: "queue"; tip: "Add to queue"; onClicked: ps.queue() }
}
