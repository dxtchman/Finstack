import QtQuick

// Songs: all of them A to Z, or one of the smart lists, and Shuffle all.
Item {
    id: ms
    property string query: ""
    property string list: ""
    readonly property var lists: [["", "All"], ["favorites", "Favorites"], ["recentlyAdded", "Recently added"],
        ["recentlyPlayed", "Recently played"], ["mostPlayed", "Most played"]]
    Flow {
        id: chips
        x: 16
        width: parent.width - 32
        spacing: 8
        bottomPadding: 6
        Repeater { model: ms.lists; Chip { small: true; label: modelData[1]; selected: ms.list === modelData[0]; onClicked: ms.list = modelData[0] } }
        Chip { visible: ms.query === ""; small: true; icon: "shuffle"; label: "Shuffle all"; onClicked: win.shuffleLibrary() }
    }
    MusicGrid {
        anchors { left: parent.left; right: parent.right; top: chips.bottom; topMargin: 4; bottom: parent.bottom }
        kind: "songs"
        query: ms.query
        list: ms.list
    }
}
