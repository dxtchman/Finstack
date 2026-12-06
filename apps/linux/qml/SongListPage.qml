import QtQuick
import QtQuick.Controls

// A page of songs (an album, a playlist, a mix, a song radio): the big cover, the title and what it is, Play and
// Shuffle, then the songs, as the phone lays it out, centred and kept to a readable width.
Item {
    id: pg
    property string title: ""
    property string subtitle: ""
    property string subtitleLink: ""       // an artist to open from the subtitle
    property string meta: ""
    property string cover: ""
    property var mix: null                 // a mix card's look (colours or covers) instead of a cover
    property bool roundCover: false
    property string placeholder: "music"
    property var songs: null               // null while loading
    property string error: ""
    property bool numbered: false
    property bool showAlbum: true
    property bool showQueue: true
    property bool alwaysButtons: false     // Play and Shuffle even with no songs listed (an artist)
    property string emptyText: "No songs here."
    property var menuFor: null             // function(song) → song menu options
    property Component extra: null         // more under the buttons
    property Component footer: null        // more after the songs (an artist's albums)
    signal play(var song)
    signal shuffle()
    signal queue()
    readonly property real column: Math.min(900, width - 32)
    // The rows: songs, with "Disc 2" between discs on an album.
    readonly property var rows: {
        var out = [], list = songs || []
        var discs = {}
        list.forEach(function(s) { discs[s.parentIndex] = true })
        var many = Object.keys(discs).length > 1
        for (var i = 0; i < list.length; i++) {
            if (numbered && many && (i === 0 || list[i - 1].parentIndex !== list[i].parentIndex)) out.push({ disc: list[i].parentIndex })
            out.push({ song: list[i] })
        }
        return out
    }

    BackBar { id: bar; width: parent.width; title: pg.title; onBack: win.back() }
    ListView {
        id: lv
        anchors { left: parent.left; right: parent.right; top: bar.bottom; bottom: parent.bottom }
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        bottomMargin: win.bottomRoom
        model: pg.rows
        ScrollBar.vertical: GlassScrollBar {}
        header: Column {
            width: lv.width
            spacing: 0
            topPadding: 4
            bottomPadding: 14
            Item {
                anchors.horizontalCenter: parent.horizontalCenter
                width: pg.roundCover ? 200 : 240
                height: width
                Cover {
                    anchors.fill: parent
                    visible: !pg.mix
                    source: pg.cover
                    round: pg.roundCover
                    placeholder: pg.placeholder
                }
                MixCard {
                    visible: !!pg.mix
                    width: parent.width
                    showText: false
                    mix: pg.mix ? ({ c1: pg.mix.c1, c2: pg.mix.c2, covers: pg.mix.covers, title: pg.title }) : ({})
                }
            }
            Text {
                topPadding: 16
                width: pg.column
                anchors.horizontalCenter: parent.horizontalCenter
                horizontalAlignment: Text.AlignHCenter
                text: pg.title
                color: Theme.text
                font.pixelSize: Theme.titleLarge
                font.weight: Font.Bold
                wrapMode: Text.WordWrap
            }
            Text {
                id: subtitle
                anchors.horizontalCenter: parent.horizontalCenter
                topPadding: 4
                bottomPadding: 2
                visible: pg.subtitle !== ""
                width: Math.min(implicitWidth, pg.column)
                horizontalAlignment: Text.AlignHCenter
                text: pg.subtitle
                color: Theme.accent
                font.pixelSize: Theme.titleSmall
                font.weight: Font.Medium
                font.underline: pg.subtitleLink !== "" && linkHover.hovered
                elide: Text.ElideRight
                HoverHandler { id: linkHover; cursorShape: pg.subtitleLink !== "" ? Qt.PointingHandCursor : Qt.ArrowCursor }
                TapHandler { enabled: pg.subtitleLink !== ""; onTapped: win.openArtist(pg.subtitleLink) }
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: text !== ""
                topPadding: 2
                width: Math.min(implicitWidth, pg.column)
                text: pg.meta
                color: Theme.dim
                font.pixelSize: Theme.bodySmall
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
            }
            Item { width: 1; height: 16 }
            PlayShuffle {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: pg.alwaysButtons || (!!pg.songs && pg.songs.length > 0)
                showQueue: pg.showQueue
                onPlay: pg.play(null)
                onShuffle: pg.shuffle()
                onQueue: pg.queue()
            }
            Loader { anchors.horizontalCenter: parent.horizontalCenter; sourceComponent: pg.extra; active: pg.extra !== null }
            Item { width: 1; height: 10 }
            Spinner { anchors.horizontalCenter: parent.horizontalCenter; visible: pg.songs === null && pg.error === ""; size: 26 }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: pg.error !== ""
                width: pg.column
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: pg.error
                color: Theme.error
                font.pixelSize: Theme.bodyMedium
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: !!pg.songs && pg.songs.length === 0 && pg.error === "" && pg.emptyText !== ""
                text: pg.emptyText
                color: Theme.dim
                font.pixelSize: Theme.bodyMedium
            }
        }
        footer: Loader { width: lv.width; sourceComponent: pg.footer; active: pg.footer !== null }
        delegate: Item {
            width: lv.width
            height: modelData.disc !== undefined ? 40 : 58
            Text {
                visible: modelData.disc !== undefined
                x: (lv.width - pg.column) / 2 + 16
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 6
                text: "Disc " + modelData.disc
                color: Theme.dim
                font.pixelSize: Theme.labelLarge
                font.weight: Font.Medium
            }
            SongRow {
                visible: modelData.song !== undefined
                x: (lv.width - pg.column) / 2
                width: pg.column
                song: modelData.song || ({})
                useLead: pg.numbered
                lead: modelData.song && modelData.song.index > 0 ? String(modelData.song.index) : ""
                showAlbum: pg.showAlbum
                menuOptions: pg.menuFor && modelData.song ? pg.menuFor(modelData.song) : ({ showAlbum: pg.showAlbum })
                onPlay: pg.play(modelData.song)
            }
        }
    }
}
