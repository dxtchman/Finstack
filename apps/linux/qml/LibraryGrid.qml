import QtQuick

// A film or show library: Unwatched, Favourites and a genre, the sort, "N items", then the posters a page at a time,
// with the glass letter scrubber down the right while it's sorted by name.
Item {
    id: lib
    property string accountId: ""
    property string parentId: ""
    property string search: ""
    property bool active: true
    property string sort: "name"
    property bool descending: false
    property bool unwatched: false
    property bool favorites: false
    property string genre: ""
    property var genres: []
    property var letters: []
    readonly property var sorts: [["name", "Name"], ["dateAdded", "Date added"], ["premiereDate", "Release date"], ["rating", "Rating"],
        ["criticRating", "Critics' rating"], ["runtime", "Length"], ["datePlayed", "Last watched"], ["random", "Random"]]
    readonly property var filters: {
        var p = { accountId: accountId, parentId: parentId }
        if (unwatched) p.played = false
        if (favorites) p.favorite = true
        if (genre !== "") p.genres = [genre]
        return p
    }
    readonly property var params: {
        var p = JSON.parse(JSON.stringify(filters))
        p.sortBy = sort
        p.descending = descending
        p.grid = true
        if (search !== "") p.search = search
        return p
    }
    onParamsChanged: reloadLater.restart()
    Timer { id: reloadLater; interval: 10; onTriggered: lib.reload() }
    Component.onCompleted: {
        core.call("items.genres", { accountId: accountId, parentId: parentId }, function(ok, r) { if (ok) lib.genres = r.genres || [] })
        reload()
    }
    Connections { target: win; function onRefreshCountChanged() { lib.reload() } }
    function reload() {
        grid.params = params
        grid.reset()
        if (sort !== "name" || descending || search !== "") { letters = []; return }
        var asked = JSON.stringify(filters)
        core.call("items.letters", filters, function(ok, r) {
            if (!ok || asked !== JSON.stringify(lib.filters)) return
            lib.letters = (r.letters || []).map(function(l) { return { letter: l[0], start: l[1] } })
        })
    }
    function sortName() { for (var i = 0; i < sorts.length; i++) if (sorts[i][0] === sort) return sorts[i][1]; return "Sort" }

    // The filters, and the sort beside them.
    Row {
        id: filterRow
        x: 16
        spacing: 8
        Chip { small: true; label: "Unwatched"; selected: lib.unwatched; onClicked: lib.unwatched = !lib.unwatched }
        Chip { small: true; label: "Favourites"; selected: lib.favorites; onClicked: lib.favorites = !lib.favorites }
        Chip {
            id: genreChip
            visible: lib.genres.length > 0
            small: true
            label: (lib.genre || "Genre") + "  ⌄"
            selected: lib.genre !== ""
            onClicked: win.showMenu(genreChip, 0, genreChip.height + 6, [{ text: "All genres", chosen: lib.genre === "", action: function() { lib.genre = "" } }].concat(
                lib.genres.map(function(g) { return { text: g, chosen: lib.genre === g, action: function() { lib.genre = g } } })), false)
        }
    }
    Chip {
        id: sortChip
        anchors { right: parent.right; rightMargin: 16; verticalCenter: filterRow.verticalCenter }
        small: true
        icon: "sort"
        label: lib.sortName() + (lib.descending ? "  ↓" : "  ↑")
        onClicked: {
            var e = lib.sorts.map(function(s) {
                return { text: s[1], chosen: lib.sort === s[0], action: function() { if (lib.sort !== s[0]) { lib.sort = s[0]; lib.descending = s[0] !== "name" } } }
            })
            e.push({ text: lib.descending ? "Descending" : "Ascending", icon: lib.descending ? "arrowDown" : "arrowUp", action: function() { lib.descending = !lib.descending } })
            win.showMenu(sortChip, sortChip.width, sortChip.height + 6, e, true)
        }
    }

    PagedGrid {
        id: grid
        anchors { left: parent.left; right: parent.right; top: filterRow.bottom; topMargin: 8; bottom: parent.bottom }
        method: "items.list"
        pageSize: 100
        minCell: 150
        gapX: 10
        gapY: 14
        aspect: 1.5
        textRoom: 42
        scrubbed: scrubber.visible
        header: Item {
            width: grid.width - grid.pad * 2
            height: 28
            Text {
                visible: grid.total >= 0
                anchors.verticalCenter: parent.verticalCenter
                text: grid.total === 1 ? "1 item" : Theme.count(grid.total) + " items"
                color: Theme.dim
                font.pixelSize: Theme.bodySmall
            }
        }
        delegate: Item {
            width: grid.artW
            height: grid.cellHeight
            readonly property var it: { grid.version; return grid.at(index) }
            Component.onCompleted: grid.need(index)
            PosterCard {
                width: parent.width
                item: parent.it
                folder: !!(parent.it && parent.it.isFolder && parent.it.type === "folder")
                onClicked: if (parent.it) win.openItem(parent.it)
            }
        }
    }
    Column {
        anchors.centerIn: grid
        visible: grid.total === 0 || (grid.error !== "" && grid.total <= 0)
        spacing: 8
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: grid.error !== "" ? grid.error : "Nothing matches."
            color: grid.error !== "" ? Theme.error : Theme.dim
            font.pixelSize: Theme.bodyLarge
        }
        PillButton { anchors.horizontalCenter: parent.horizontalCenter; visible: grid.error !== ""; kind: "glass"; text: "Try again"; onClicked: lib.reload() }
    }
    Spinner { anchors.centerIn: grid; visible: grid.total < 0 && grid.error === ""; size: 30; stroke: 3 }
    LetterScrubber {
        id: scrubber
        anchors { right: parent.right; top: grid.top; topMargin: 4; bottom: parent.bottom; bottomMargin: win.bottomRoom }
        width: 120
        letters: lib.letters
        onPick: function(start) { grid.need(start); grid.positionViewAtIndex(start, GridView.Beginning) }
    }
}
