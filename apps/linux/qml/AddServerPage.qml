import QtQuick

// Another server, from Profile.
Item {
    BackBar { id: bar; width: parent.width; title: ""; onBack: win.back() }
    ServerSetup {
        anchors.fill: parent
        canCancel: true
        onCancel: win.back()
        onDone: { win.refresh(); win.back() }
    }
}
