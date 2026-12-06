import QtQuick
import QtQuick.Controls

// Stats, as the phone has them: how much you listened (minutes, plays, artists), your listening personality, your top
// songs, artists, albums and genres, listening over time and by hour and weekday, streaks, for the week, month, year
// or all time (music.stats). Under them your taste profile (music.taste): the genres and artists it leans toward, what
// you've played lately, artists you might like, what counts for and against, and what's left out (Allow lets it back).
Item {
    id: pg
    property string startAt: ""            // "taste": opened scrolled to the taste profile
    property string period: "month"
    property var stats: null
    property bool statsDone: false
    property var cache: ({})
    property var taste: null
    property var picks: null
    property string error: ""
    readonly property var s: stats || ({})
    readonly property var t: taste || ({})
    readonly property real column: Math.min(900, width - 40)
    readonly property var periods: [["week", "Week"], ["month", "Month"], ["year", "Year"], ["all", "All time"]]
    readonly property var weekdays: ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"]
    readonly property var weekdayNames: ["Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"]
    readonly property var topGenres: s.topGenres || []
    readonly property real topGenreShare: topGenres.length ? Math.max(0.0001, topGenres[0].share || 0) : 1
    readonly property int leftOutCount: (t.leftOut || []).length + (t.blockedArtists || []).length

    // "12 AM", "9 AM", "Noon"-less: as the phone writes the hours.
    function hourName(h) { return h === 0 ? "12 AM" : h < 12 ? h + " AM" : h === 12 ? "12 PM" : (h - 12) + " PM" }
    // The line under the period: what it covers and how it compares with the one before.
    readonly property string changeText: {
        if (s.change === undefined || s.change === null) return ""
        var before = ({ week: "the week before", month: "the 30 days before", year: "last year" })[s.period] || "before"
        if (s.change === 0) return "The same as " + before
        return Math.abs(s.change) + "% " + (s.change > 0 ? "more" : "less") + " than " + before
    }
    function load() {
        var p = period
        if (cache[p]) stats = cache[p]
        core.call("music.stats", { accountId: win.musicAccount, period: p }, function(ok, r) {
            if (ok) {
                var c = pg.cache
                c[p] = r
                pg.cache = c
            }
            if (pg.period !== p) return
            if (ok) { pg.stats = r; pg.error = "" } else pg.error = r.message || ""
            pg.statsDone = true
            pg.maybeScroll()
        })
    }
    function loadTaste() {
        core.call("music.taste.picks", { accountId: win.musicAccount }, function(ok, r) { if (ok) pg.picks = r })
        core.call("music.taste", { accountId: win.musicAccount }, function(ok, r) {
            pg.taste = ok ? r : ({})
            pg.maybeScroll()
        })
    }
    // Opened for the taste profile: scrolled there once both have loaded (the stats above change its place).
    function maybeScroll() { if (startAt === "taste" && statsDone && taste !== null) scrollLater.restart() }
    Timer {
        id: scrollLater
        interval: 80
        onTriggered: {
            var y = tasteHead.mapToItem(col, 0, 0).y
            flick.contentY = Math.max(0, Math.min(y, flick.contentHeight - flick.height))
            pg.startAt = ""
        }
    }
    // Lets a song back in (a dislike, or skipped twice lately) or unblocks an artist.
    function allow(kind, id) {
        core.call("music.unblock", { accountId: win.musicAccount, kind: kind, id: id }, function(ok, r) {
            if (ok) { win.musicVersion++; pg.loadTaste() } else win.say(r.message)
        })
    }
    onPeriodChanged: load()
    Component.onCompleted: { load(); loadTaste() }

    // A number and what it counts, on glass.
    component Tile: GlassCard {
        id: tile
        property string value: ""
        property string label: ""
        radius: Theme.cardRadius
        height: 84
        Column {
            x: 16
            width: tile.width - 32
            anchors.verticalCenter: parent.verticalCenter
            Text { width: parent.width; text: tile.value; color: Theme.text; font.pixelSize: 26; font.weight: Font.Bold; elide: Text.ElideRight }
            Text { width: parent.width; text: tile.label; color: Theme.dim; font.pixelSize: Theme.bodySmall; elide: Text.ElideRight }
        }
    }
    // Bars side by side, the biggest the full height, brighter the bigger; labels under some of them.
    component Bars: Item {
        id: bars
        property var values: []
        property var labels: []
        property real barHeight: 90
        height: barHeight + 22
        readonly property real most: { var m = 0; for (var i = 0; i < values.length; i++) m = Math.max(m, values[i] || 0); return Math.max(1, m) }
        readonly property real slot: values.length ? width / values.length : width
        Repeater {
            model: bars.values.length
            Item {
                x: index * bars.slot
                width: bars.slot
                height: bars.height
                readonly property real v: (bars.values[index] || 0) / bars.most
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: bars.barHeight - height
                    width: Math.max(2, bars.slot * 0.62)
                    height: Math.max(3, parent.v * bars.barHeight)
                    radius: Math.min(width / 2, 4)
                    color: Qt.rgba(1, 1, 1, 0.3 + 0.65 * parent.v)
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: bars.barHeight + 5
                    text: bars.labels[index] || ""
                    color: Theme.dim
                    font.pixelSize: Theme.labelSmall
                }
            }
        }
    }
    // An artist, album or might-like as a rounded-square picture with its name and a line under it.
    component Picture: Item {
        id: pic
        property var entry: ({})
        property string line: ""
        property string placeholder: "person"
        signal picked()
        width: 132
        height: art.height + 48
        Cover { id: art; width: pic.width; height: pic.width; radius: 18; source: pic.entry.image || ""; placeholder: pic.placeholder }
        Text {
            id: name
            anchors { top: art.bottom; topMargin: 6 }
            width: pic.width
            text: pic.entry.name || ""
            color: Theme.text
            font.pixelSize: Theme.bodyMedium
            font.weight: Font.DemiBold
            elide: Text.ElideRight
        }
        Text { anchors.top: name.bottom; width: pic.width; text: pic.line; color: Theme.dim; font.pixelSize: Theme.bodySmall; elide: Text.ElideRight }
        Press { target: art; hoverScale: 1.04; pressScale: 0.95; onClicked: pic.picked() }
    }
    // A label and what it's worth, in the for and against cards.
    component Weight: Item {
        id: w
        property var entry: ({})
        width: parent ? parent.width : 300
        height: wcol.height + 10
        Column {
            id: wcol
            width: w.width - countText.width - 12
            Text { width: parent.width; text: w.entry.label || ""; color: Theme.text; font.pixelSize: Theme.bodyMedium; wrapMode: Text.WordWrap }
            Text { width: parent.width; text: w.entry.weight || ""; color: Theme.dim; font.pixelSize: Theme.bodySmall; wrapMode: Text.WordWrap }
        }
        Text { id: countText; anchors.right: parent.right; text: Theme.count(w.entry.count || 0); color: Theme.text; font.pixelSize: Theme.titleSmall; font.weight: Font.Bold }
    }

    Header {
        id: header
        width: parent.width
        settingsMode: true
        title: "Stats"
        onBack: win.back()
    }
    Flickable {
        id: flick
        anchors { left: parent.left; right: parent.right; top: header.bottom; bottom: parent.bottom }
        contentHeight: col.height + win.bottomRoom
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: GlassScrollBar {}
        Column {
            id: col
            x: 20
            width: pg.column
            spacing: 12
            topPadding: 4

            Row {
                spacing: 8
                Repeater {
                    model: pg.periods
                    Chip { label: modelData[1]; selected: pg.period === modelData[0]; onClicked: pg.period = modelData[0] }
                }
            }
            Text {
                visible: !!pg.stats
                width: parent.width
                text: [pg.s.label || "", pg.changeText].filter(function(x) { return x !== "" }).join("  ·  ")
                color: Theme.dim
                font.pixelSize: Theme.bodyMedium
                elide: Text.ElideRight
            }
            Item {
                visible: !pg.statsDone && !pg.stats
                width: parent.width
                height: 80
                Spinner { anchors.centerIn: parent; size: 28 }
            }
            Text { visible: pg.error !== ""; width: parent.width; text: pg.error; color: Theme.error; font.pixelSize: Theme.bodyMedium; wrapMode: Text.WordWrap }

            // ------------------------------------------------ how much
            Row {
                visible: !!pg.stats
                width: parent.width
                spacing: 12
                Tile { width: (col.width - 24) / 3; value: Theme.count(pg.s.minutes || 0); label: "Minutes" }
                Tile { width: (col.width - 24) / 3; value: Theme.count(pg.s.plays || 0); label: "Plays" }
                Tile { width: (col.width - 24) / 3; value: Theme.count(pg.s.artists || 0); label: "Artists" }
            }
            GlassCard {
                visible: !!pg.s.personality && (pg.s.plays || 0) > 0
                width: parent.width
                height: persCol.height + 28
                radius: Theme.cardRadius
                Column {
                    id: persCol
                    x: 18
                    y: 14
                    width: parent.width - 36
                    spacing: 2
                    Text { text: "Your listening personality"; color: Theme.dim; font.pixelSize: Theme.labelMedium }
                    Text { width: parent.width; text: pg.s.personality ? pg.s.personality.name || "" : ""; color: Theme.text; font.pixelSize: Theme.titleLarge; font.weight: Font.Bold; elide: Text.ElideRight }
                    Text { width: parent.width; text: pg.s.personality ? pg.s.personality.line || "" : ""; color: Theme.dim; font.pixelSize: Theme.bodyMedium; wrapMode: Text.WordWrap }
                }
            }
            Text {
                visible: pg.statsDone && !!pg.stats && !((pg.s.plays || 0) > 0)
                width: parent.width
                text: "Nothing here yet for this time. A song counts once you've listened to it for 30 seconds."
                color: Theme.dim
                font.pixelSize: Theme.bodyMedium
                wrapMode: Text.WordWrap
            }

            // ------------------------------------------------ the tops
            SectionTitle { visible: (pg.s.topSongs || []).length > 0; text: "Top songs" }
            Column {
                width: parent.width
                Repeater {
                    model: pg.s.topSongs || []
                    Item {
                        width: col.width
                        height: 58
                        Rectangle { anchors.fill: parent; radius: 14; color: Qt.rgba(1, 1, 1, songPress.pressed ? 0.08 : (songPress.containsMouse ? 0.045 : 0)) }
                        Text {
                            id: rank
                            x: 4
                            width: 28
                            anchors.verticalCenter: parent.verticalCenter
                            text: index + 1
                            color: Theme.text
                            font.pixelSize: Theme.titleSmall
                            font.weight: Font.Bold
                            horizontalAlignment: Text.AlignHCenter
                        }
                        Cover { id: songCover; anchors { left: rank.right; leftMargin: 8; verticalCenter: parent.verticalCenter } width: 44; height: 44; radius: 6; source: modelData.image || "" }
                        Column {
                            anchors { left: songCover.right; leftMargin: 12; right: songPlays.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                            Text { width: parent.width; text: modelData.name || ""; color: Theme.text; font.pixelSize: Theme.bodyLarge; elide: Text.ElideRight }
                            Text { width: parent.width; text: modelData.artist || ""; color: Theme.dim; font.pixelSize: Theme.bodySmall; elide: Text.ElideRight }
                        }
                        Text { id: songPlays; anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter } text: Theme.plural(modelData.plays || 0, "play", "plays"); color: Theme.dim; font.pixelSize: Theme.bodySmall }
                        Press {
                            id: songPress
                            target: null
                            onClicked: win.playIds((pg.s.topSongs || []).map(function(x) { return x.id }), modelData.id, false)
                        }
                    }
                }
            }
            SectionTitle { visible: (pg.s.topArtists || []).length > 0; text: "Top artists" }
            Flow {
                visible: (pg.s.topArtists || []).length > 0
                width: parent.width
                spacing: 14
                Repeater {
                    model: pg.s.topArtists || []
                    Picture {
                        entry: modelData
                        line: (index + 1) + ".  " + Theme.plural(modelData.plays || 0, "play", "plays")
                        onPicked: if (modelData.id) win.openArtist(modelData.id)
                    }
                }
            }
            SectionTitle { visible: (pg.s.topAlbums || []).length > 0; text: "Top albums" }
            Flow {
                visible: (pg.s.topAlbums || []).length > 0
                width: parent.width
                spacing: 14
                Repeater {
                    model: pg.s.topAlbums || []
                    Picture {
                        entry: modelData
                        placeholder: "album"
                        line: modelData.artist || ""
                        onPicked: if (modelData.id) win.openAlbum(modelData.id)
                    }
                }
            }
            SectionTitle { visible: pg.topGenres.length > 0; text: "Top genres" }
            Repeater {
                model: pg.topGenres
                Column {
                    width: col.width
                    spacing: 5
                    Item {
                        width: parent.width
                        height: 20
                        Text { text: modelData.name || ""; color: Theme.text; font.pixelSize: Theme.bodyMedium }
                        Text { anchors.right: parent.right; text: Theme.count(modelData.minutes || 0) + " min"; color: Theme.dim; font.pixelSize: Theme.bodySmall }
                    }
                    Rectangle {
                        width: Math.max(8, parent.width * Math.min(1, (modelData.share || 0) / pg.topGenreShare))
                        height: 8
                        radius: 4
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0; color: Theme.hex(modelData.c1, "#9a9a9a") }
                            GradientStop { position: 1; color: Theme.hex(modelData.c2, "#5a5a5a") }
                        }
                    }
                }
            }

            // ------------------------------------------------ when
            SectionTitle { visible: (pg.s.timeline || []).length > 1 && (pg.s.plays || 0) > 0; text: "Over time" }
            GlassCard {
                visible: (pg.s.timeline || []).length > 1 && (pg.s.plays || 0) > 0
                width: parent.width
                height: timeBars.height + 32
                radius: Theme.cardRadius
                Bars {
                    id: timeBars
                    x: 16
                    y: 16
                    width: parent.width - 32
                    readonly property var line: pg.s.timeline || []
                    readonly property int every: Math.max(1, Math.ceil(line.length / 8))
                    values: line.map(function(d) { return d.minutes || 0 })
                    labels: line.map(function(d, i) { return i % timeBars.every === 0 ? (d.label || "") : "" })
                }
            }
            SectionTitle { visible: (pg.s.plays || 0) > 0; text: "When you listen" }
            GlassCard {
                visible: (pg.s.plays || 0) > 0
                width: parent.width
                height: whenCol.height + 32
                radius: Theme.cardRadius
                Column {
                    id: whenCol
                    x: 16
                    y: 16
                    width: parent.width - 32
                    spacing: 10
                    Text { text: "By hour"; color: Theme.dim; font.pixelSize: Theme.labelMedium }
                    Bars {
                        width: parent.width
                        values: pg.s.byHour || []
                        labels: (pg.s.byHour || []).map(function(v, h) { return h % 6 === 0 ? pg.hourName(h) : "" })
                    }
                    Text { text: "By day of the week"; color: Theme.dim; font.pixelSize: Theme.labelMedium }
                    Bars { width: parent.width; barHeight: 70; values: pg.s.byWeekday || []; labels: pg.weekdays }
                }
            }
            Flow {
                visible: (pg.s.plays || 0) > 0
                width: parent.width
                spacing: 12
                readonly property real tileW: width >= 700 ? (width - 36) / 4 : (width - 12) / 2
                Tile { width: parent.tileW; value: pg.s.peakHour >= 0 ? pg.hourName(pg.s.peakHour) : "—"; label: "Most listened hour" }
                Tile { width: parent.tileW; value: pg.s.peakWeekday >= 0 ? pg.weekdayNames[pg.s.peakWeekday] : "—"; label: "Most listened day" }
                Tile { width: parent.tileW; value: Theme.plural(pg.s.streak ? pg.s.streak.longest || 0 : 0, "day", "days"); label: "Longest streak" }
                Tile { width: parent.tileW; value: Theme.plural(pg.s.streak ? pg.s.streak.current || 0 : 0, "day", "days"); label: "Streak now" }
            }
            Text {
                visible: !!pg.s.busiestDay
                width: parent.width
                text: pg.s.busiestDay ? "Your biggest day: " + (pg.s.busiestDay.label || pg.s.busiestDay.date || "") + ", " + Theme.count(pg.s.busiestDay.minutes || 0) + " minutes" : ""
                color: Theme.dim
                font.pixelSize: Theme.bodyMedium
                wrapMode: Text.WordWrap
            }
            SectionTitle { visible: (pg.s.devices || []).length > 1; text: "Where you listened" }
            Repeater {
                model: (pg.s.devices || []).length > 1 ? pg.s.devices : []
                Item {
                    width: col.width
                    height: 30
                    Text { anchors.verticalCenter: parent.verticalCenter; text: modelData.name || ""; color: Theme.text; font.pixelSize: Theme.bodyMedium }
                    Text {
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        text: Theme.plural(modelData.plays || 0, "play", "plays") + "  ·  " + Theme.count(modelData.minutes || 0) + " min"
                        color: Theme.dim
                        font.pixelSize: Theme.bodySmall
                    }
                }
            }

            // ------------------------------------------------ your taste profile
            Text {
                id: tasteHead
                topPadding: 28
                text: "Your taste profile"
                color: Theme.text
                font.pixelSize: Theme.titleLarge
                font.weight: Font.Bold
            }
            Text {
                width: parent.width
                text: "What your mixes, radio and the DJ go by: learned from what you play, skip, like and leave out."
                color: Theme.dim
                font.pixelSize: Theme.bodyMedium
                wrapMode: Text.WordWrap
            }
            Item {
                visible: pg.taste === null
                width: parent.width
                height: 60
                Spinner { anchors.centerIn: parent; size: 24 }
            }
            GlassCard {
                visible: !!pg.picks
                width: parent.width
                height: 70
                radius: Theme.cardRadius
                Column {
                    x: 16
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 32
                    Text { text: "Your favorite genres and artists"; color: Theme.text; font.pixelSize: Theme.titleSmall; font.weight: Font.DemiBold }
                    Text { width: parent.width; text: pg.picks ? pg.picks.describe || "None picked yet" : ""; color: Theme.dim; font.pixelSize: Theme.bodySmall; elide: Text.ElideRight }
                }
            }
            Row {
                visible: pg.taste !== null
                width: parent.width
                spacing: 12
                Tile { width: (col.width - 24) / 3; value: Theme.count(pg.t.listens || 0); label: "Listens" }
                Tile { width: (col.width - 24) / 3; value: Theme.count(pg.t.liked || 0); label: "Songs liked" }
                Tile { width: (col.width - 24) / 3; value: Theme.count(pg.leftOutCount); label: "Left out" }
            }
            Text {
                visible: pg.taste !== null && !((pg.t.listens || 0) > 0)
                width: parent.width
                text: "Your taste profile fills in as you listen: songs you play through count for them, songs you skip against."
                color: Theme.dim
                font.pixelSize: Theme.bodyMedium
                wrapMode: Text.WordWrap
            }

            SectionTitle { visible: (pg.t.genres || []).length > 0; text: "Genres you lean toward" }
            Repeater {
                model: pg.t.genres || []
                Column {
                    width: col.width
                    spacing: 5
                    Item {
                        width: parent.width
                        height: 20
                        Text { text: modelData.name || ""; color: Theme.text; font.pixelSize: Theme.bodyMedium }
                        Text { anchors.right: parent.right; text: Math.round(modelData.percent || 0) + "%"; color: Theme.dim; font.pixelSize: Theme.bodySmall }
                    }
                    Rectangle {
                        width: Math.max(8, parent.width * Math.max(0.04, Math.min(1, modelData.share || 0)))
                        height: 8
                        radius: 4
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0; color: Theme.hex(modelData.c1, "#9a9a9a") }
                            GradientStop { position: 1; color: Theme.hex(modelData.c2, "#5a5a5a") }
                        }
                    }
                }
            }
            SectionTitle { visible: (pg.t.artists || []).length > 0; text: "Artists you lean toward" }
            Repeater {
                model: pg.t.artists || []
                Item {
                    width: col.width
                    height: 50
                    Cover { id: face; width: 40; height: 40; radius: 10; anchors.verticalCenter: parent.verticalCenter; source: modelData.image || ""; placeholder: "person" }
                    Column {
                        anchors { left: face.right; leftMargin: 12; right: parent.right; verticalCenter: parent.verticalCenter }
                        spacing: 5
                        Item {
                            width: parent.width
                            height: 18
                            Text { width: parent.width - 60; text: modelData.name || ""; color: Theme.text; font.pixelSize: Theme.bodyMedium; elide: Text.ElideRight }
                            Text { anchors.right: parent.right; text: Math.round(modelData.percent || 0) + "%"; color: Theme.dim; font.pixelSize: Theme.bodySmall }
                        }
                        Rectangle { width: Math.max(6, parent.width * Math.max(0.04, Math.min(1, modelData.share || 0))); height: 6; radius: 3; color: Theme.text }
                    }
                    Press { target: null; enabled: !!modelData.id; onClicked: win.openArtist(modelData.id) }
                }
            }
            SectionTitle {
                visible: !!pg.t.lately && ((pg.t.lately.genres || []).length > 0 || (pg.t.lately.artists || []).length > 0)
                text: "Lately"
            }
            Flow {
                visible: !!pg.t.lately
                width: parent.width
                spacing: 8
                Repeater {
                    model: pg.t.lately ? pg.t.lately.genres || [] : []
                    Chip { label: modelData.name || ""; onClicked: if (modelData.id) win.open("genre", { family: modelData.id, genre: modelData.name || "" }) }
                }
                Repeater {
                    model: pg.t.lately ? pg.t.lately.artists || [] : []
                    Chip { label: modelData.name || ""; icon: "person"; onClicked: if (modelData.id) win.openArtist(modelData.id) }
                }
            }
            SectionTitle { visible: (pg.t.mightLike || []).length > 0; text: "You might like" }
            Flow {
                visible: (pg.t.mightLike || []).length > 0
                width: parent.width
                spacing: 14
                Repeater {
                    model: pg.t.mightLike || []
                    Picture { entry: modelData; line: modelData.why || ""; onPicked: if (modelData.id) win.openArtist(modelData.id) }
                }
            }
            SectionTitle { visible: (pg.t.timeOfDay || []).length > 0; text: "Through the day" }
            Repeater {
                model: pg.t.timeOfDay || []
                Column {
                    width: col.width
                    bottomPadding: 4
                    Text { text: (modelData.label || "") + (modelData.hours ? "  ·  " + modelData.hours : ""); color: Theme.text; font.pixelSize: Theme.bodyMedium; font.weight: Font.DemiBold }
                    Text {
                        width: parent.width
                        text: [(modelData.genres || []).join(", "), (modelData.artists || []).join(", ")].filter(function(x) { return x !== "" }).join("  ·  ")
                        color: Theme.dim
                        font.pixelSize: Theme.bodySmall
                        wrapMode: Text.WordWrap
                    }
                }
            }
            Flow {
                visible: (pg.t["for"] || []).length > 0 || (pg.t.against || []).length > 0
                width: parent.width
                spacing: 12
                readonly property real cardW: width >= 640 ? (width - 12) / 2 : width
                Repeater {
                    model: [["What counts for you", pg.t["for"] || []], ["What counts against", pg.t.against || []]]
                    GlassCard {
                        visible: modelData[1].length > 0
                        width: parent.cardW
                        height: weightCol.height + 28
                        radius: Theme.cardRadius
                        Column {
                            id: weightCol
                            x: 16
                            y: 14
                            width: parent.width - 32
                            spacing: 4
                            Text { text: modelData[0]; color: Theme.text; font.pixelSize: Theme.titleSmall; font.weight: Font.DemiBold; bottomPadding: 4 }
                            Repeater { model: modelData[1]; Weight { entry: modelData } }
                        }
                    }
                }
            }
            SectionTitle { visible: pg.leftOutCount > 0; text: "Left out" }
            Repeater {
                model: pg.t.leftOut || []
                Item {
                    width: col.width
                    height: 48
                    Column {
                        anchors { left: parent.left; right: allowSong.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                        Text { width: parent.width; text: modelData.name || ""; color: Theme.text; font.pixelSize: Theme.bodyLarge; elide: Text.ElideRight }
                        Text { text: modelData.why === "skipped" ? "Skipped twice lately" : "You said don't play it"; color: Theme.dim; font.pixelSize: Theme.bodySmall }
                    }
                    PillButton {
                        id: allowSong
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        kind: "text"
                        text: "Allow"
                        onClicked: pg.allow(modelData.kind || (modelData.why === "skipped" ? "skips" : "song"), modelData.id)
                    }
                }
            }
            Repeater {
                model: pg.t.blockedArtists || []
                Item {
                    width: col.width
                    height: 48
                    Column {
                        anchors { left: parent.left; right: unblock.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                        Text { width: parent.width; text: modelData.name || ""; color: Theme.text; font.pixelSize: Theme.bodyLarge; elide: Text.ElideRight }
                        Text { text: "Artist you blocked"; color: Theme.dim; font.pixelSize: Theme.bodySmall }
                    }
                    PillButton {
                        id: unblock
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        kind: "text"
                        text: "Unblock"
                        onClicked: pg.allow("artist", modelData.id)
                    }
                }
            }
            SectionTitle { visible: (pg.t.devices || []).length > 0; text: "Learned on" }
            Repeater {
                model: pg.t.devices || []
                Item {
                    width: col.width
                    height: 30
                    Text { anchors.verticalCenter: parent.verticalCenter; text: (modelData.name || "") + (modelData.here ? " (this computer)" : ""); color: Theme.text; font.pixelSize: Theme.bodyMedium }
                    Text { anchors { right: parent.right; verticalCenter: parent.verticalCenter } text: Theme.plural(modelData.listens || 0, "listen", "listens"); color: Theme.dim; font.pixelSize: Theme.bodySmall }
                }
            }
            SectionTitle { visible: (pg.t.how || []).length > 0; text: "How it works" }
            Repeater {
                model: pg.t.how || []
                Text { width: col.width; text: modelData; color: Theme.dim; font.pixelSize: Theme.bodySmall; wrapMode: Text.WordWrap; lineHeight: 1.2 }
            }
        }
    }
}
