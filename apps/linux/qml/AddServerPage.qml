import QtQuick

// Another server, from Profile.
Item {
    BackBar { id: bar; width: parent.width; title: ""; onBack: win.back() }
    ServerSetup {
        anchors { left: parent.left; right: parent.right; top: bar.bottom; bottom: parent.bottom }
        canCancel: true
        onCancel: win.back()
        onDone: { win.refresh(); win.back() }
    }
}
