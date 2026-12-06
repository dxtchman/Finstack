import QtQuick

// A library or folder opened on its own page.
Item {
    id: pg
    property string accountId: ""
    property string parentId: ""
    property string title: ""
    BackBar { id: bar; width: parent.width; title: pg.title; onBack: win.back() }
    LibraryGrid {
        anchors { left: parent.left; right: parent.right; top: bar.bottom; bottom: parent.bottom }
        accountId: pg.accountId
        parentId: pg.parentId
    }
}
