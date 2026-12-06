import QtQuick

// The Media tab, laid out as Music's: the search box, the sections under it (Home, then each film and show
// library), and the section. Home with words in the search box shows what the search finds across the servers; a
// library with words in it finds them in that library.
Item {
    id: tab
    property string section: "home"
    readonly property string query: search.text.trim()
    readonly property var sections: [{ id: "home", title: "Home" }].concat(win.mediaLibraries.map(function(l) {
        return { id: l.accountId + "/" + l.id, title: l.name, library: l }
    }))
    property string debounced: ""
    onQueryChanged: queryTimer.restart()
    Timer { id: queryTimer; interval: 350; onTriggered: tab.debounced = tab.query }
    // The start option's section, else the one you were on last time (when that library is still there).
    Component.onCompleted: {
        if (win.dev.section && win.dev.tab === "media") section = win.dev.section === "library" && sections.length > 1 ? sections[1].id : win.dev.section
        else if (sections.some(function(s) { return s.id === win.place.mediaSection })) section = win.place.mediaSection
        win.mediaSection = section
    }
    onSectionChanged: win.mediaSection = section
    Connections { target: win; function onFindRequested() { if (tab.visible) search.focusSearch() } }

    SearchField {
        id: search
        x: 16
        y: 4
        width: parent.width - 32
        placeholder: "Search films, shows and people"
        text: win.dev.query && win.dev.tab === "media" ? win.dev.query : ""
    }
    ChipRow {
        id: chips
        anchors { left: parent.left; right: parent.right; top: search.bottom; topMargin: 10 }
        height: 36
        model: tab.sections
        current: { for (var i = 0; i < tab.sections.length; i++) if (tab.sections[i].id === tab.section) return i; return 0 }
        delegate: Chip {
            anchors.verticalCenter: parent ? parent.verticalCenter : undefined
            label: modelData.title
            selected: modelData.id === tab.section
            onClicked: tab.section = modelData.id
        }
    }
    Item {
        id: body
        anchors { left: parent.left; right: parent.right; top: chips.bottom; topMargin: 10; bottom: parent.bottom }
        clip: true
        Section {
            chosen: tab.section === "home" && tab.debounced === ""
            sourceComponent: MediaHome {}
        }
        Section {
            chosen: tab.section === "home" && tab.debounced !== ""
            sourceComponent: MediaSearch { query: tab.debounced }
        }
        Repeater {
            model: win.mediaLibraries
            Section {
                chosen: tab.section === modelData.accountId + "/" + modelData.id
                sourceComponent: LibraryGrid { accountId: modelData.accountId; parentId: modelData.id; search: tab.debounced; active: parent ? parent.chosen : false }
            }
        }
    }
}
