import QtQuick
import QtQuick.Controls
import Qt5Compat.GraphicalEffects

// A film, show, episode, collection or person: the wide art fading into the page with the logo (or the title) over
// it, the facts, Play or Resume, Watched and Favourite, what it's about, what's in the file, a show's seasons and
// episodes, the cast, and more like it. A person gets their photo, films and shows.
Item {
    id: pg
    property string accountId: ""
    property string itemId: ""
    property string season: ""
    property var item: null
    property string error: ""
    property var seasons: []
    property var episodes: []
    property bool episodesLoading: false
    property var nextUp: null
    property var similar: []
    property var collection: []
    property var personMovies: []
    property var personShows: []
    property bool expanded: false
    readonly property real column: Math.min(980, width - 40)
    readonly property real side: (width - column) / 2
    readonly property var target: !item ? null : Theme.isPlayable(item) ? item : item.type === "series" ? nextUp : null
    readonly property var people: item && item.people ? item.people : []

    function p(extra) { var o = { accountId: accountId }; for (var k in extra) o[k] = extra[k]; return o }
    function reload() {
        core.call("items.get", p({ id: itemId }), function(ok, r) {
            if (!ok) { error = r.message; return }
            error = ""
            item = r
            if (r.type === "series") loadSeries()
            else if (r.type === "boxset") core.call("items.list", p({ parentId: itemId, recursive: false, sortBy: "premiereDate" }), function(ok2, l) { if (ok2) pg.collection = l.items || [] })
            else if (r.type === "person") {
                core.call("items.list", p({ personId: itemId, types: ["movie"], sortBy: "premiereDate", descending: true }), function(ok2, l) { if (ok2) pg.personMovies = l.items || [] })
                core.call("items.list", p({ personId: itemId, types: ["series"], sortBy: "premiereDate", descending: true }), function(ok2, l) { if (ok2) pg.personShows = l.items || [] })
            }
            if (r.type === "movie" || r.type === "series")
                core.call("items.similar", p({ id: itemId }), function(ok3, l) { if (ok3) pg.similar = l.items || [] })
        })
    }
    function loadSeries() {
        core.call("tv.nextUp", p({ seriesId: itemId }), function(ok, r) {
            nextUp = ok ? (r.item || null) : null
            core.call("tv.seasons", p({ seriesId: itemId }), function(ok2, s) {
                seasons = ok2 ? (s.items || []) : []
                var pick = ""
                var has = function(id) { return seasons.some(function(x) { return x.id === id }) }
                if (season && has(season)) pick = season
                else if (nextUp && nextUp.seasonId && has(nextUp.seasonId)) pick = nextUp.seasonId
                else { for (var i = 0; i < seasons.length && !pick; i++) if (seasons[i].index > 0) pick = seasons[i].id }
                if (!pick && seasons.length) pick = seasons[0].id
                chooseSeason(pick)
            })
        })
    }
    function chooseSeason(id) {
        season = id
        if (!id) { episodes = []; return }
        episodesLoading = true
        core.call("tv.episodes", p({ seriesId: itemId, seasonId: id }), function(ok, r) {
            episodesLoading = false
            episodes = ok ? (r.items || []) : []
        })
    }
    function setPlayed(played) { core.call("items.setPlayed", p({ id: item.id, played: played }), function() { pg.reload() }) }
    function setFavorite(fav) { core.call("items.setFavorite", p({ id: item.id, favorite: fav }), function() { pg.reload() }) }
    Component.onCompleted: reload()
    // Back from the player: positions and watched marks have changed.
    Connections { target: core; function onEvent(type, data) { if (type === "video.state" && data && data.ended) pg.reload() } }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.height + win.bottomRoom + 8
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        visible: !!pg.item
        ScrollBar.vertical: GlassScrollBar {}
        Column {
            id: col
            width: flick.width
            // The wide art, fading into the page, with the logo or the title over it.
            Item {
                id: hero
                width: parent.width
                visible: !!pg.item && pg.item.type !== "person"
                height: visible ? Math.round(Math.min(parent.width * 0.5, Math.max(360, win.height * 0.62))) : 0
                // The art and its shade fade into the page together.
                Item {
                    id: art
                    anchors.fill: parent
                    layer.enabled: true
                    layer.effect: OpacityMask {
                        maskSource: Rectangle {
                            width: art.width
                            height: art.height
                            gradient: Gradient {
                                GradientStop { position: 0; color: "white" }
                                GradientStop { position: 0.55; color: "white" }
                                GradientStop { position: 1; color: "transparent" }
                            }
                        }
                    }
                    Image {
                        id: backdrop
                        anchors.fill: parent
                        source: Theme.backdropImage(pg.item)
                        fillMode: Image.PreserveAspectCrop
                        verticalAlignment: Image.AlignTop
                        asynchronous: true
                        sourceSize.width: Math.min(2400, Math.ceil(width * 1.5))
                        opacity: status === Image.Ready ? 1 : 0
                        Behavior on opacity { NumberAnimation { duration: 300 } }
                    }
                    Rectangle {
                        anchors { left: parent.left; right: parent.right; top: parent.top }
                        height: 120
                        gradient: Gradient {
                            GradientStop { position: 0; color: Qt.rgba(0, 0, 0, 0.35) }
                            GradientStop { position: 1; color: "transparent" }
                        }
                    }
                    // A little shade behind the logo.
                    Rectangle {
                        anchors.fill: parent
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0; color: Qt.rgba(0, 0, 0, 0.35) }
                            GradientStop { position: 0.6; color: "transparent" }
                        }
                    }
                }
                Item {
                    x: pg.side
                    width: Math.min(pg.column, 520)
                    height: Math.min(140, hero.height * 0.3)
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 12
                    Image {
                        id: logo
                        anchors.fill: parent
                        source: Theme.images(pg.item).logo || ""
                        fillMode: Image.PreserveAspectFit
                        horizontalAlignment: Image.AlignLeft
                        verticalAlignment: Image.AlignBottom
                        asynchronous: true
                        sourceSize.height: height * 2
                        visible: source != "" && status !== Image.Error
                        mipmap: true
                    }
                    Text {
                        visible: !logo.visible
                        anchors.bottom: parent.bottom
                        width: pg.column
                        text: pg.item ? pg.item.name || "" : ""
                        color: Theme.text
                        font.pixelSize: 34
                        font.weight: Font.Bold
                        font.letterSpacing: -0.5
                        wrapMode: Text.WordWrap
                        maximumLineCount: 3
                        elide: Text.ElideRight
                    }
                }
            }
            // A person: their photo.
            Column {
                visible: !!pg.item && pg.item.type === "person"
                width: parent.width
                topPadding: 72
                spacing: 12
                Cover { anchors.horizontalCenter: parent.horizontalCenter; width: 160; height: 160; round: true; placeholder: "person"; source: Theme.image(pg.item) }
                Text { anchors.horizontalCenter: parent.horizontalCenter; text: pg.item ? pg.item.name || "" : ""; color: Theme.text; font.pixelSize: Theme.titleLarge; font.weight: Font.Bold }
            }
            // The facts.
            Column {
                x: pg.side
                width: pg.column
                topPadding: 8
                spacing: 2
                Text {
                    visible: !!pg.item && pg.item.type === "episode"
                    text: pg.item ? [pg.item.seriesName || "", Theme.episodeLabel(pg.item)].filter(function(s) { return s !== "" }).join(" · ") : ""
                    color: Theme.accent
                    font.pixelSize: Theme.titleSmall
                    font.weight: Font.DemiBold
                    font.underline: seriesHover.hovered
                    HoverHandler { id: seriesHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: if (pg.item.seriesId) win.open("details", { accountId: pg.accountId, itemId: pg.item.seriesId, season: pg.item.seasonId || "" }) }
                }
                Text { visible: text !== ""; topPadding: 2; text: Theme.facts(pg.item); color: Theme.dim; font.pixelSize: Theme.bodyMedium }
                Text { visible: text !== ""; width: parent.width; text: pg.item && pg.item.genres ? pg.item.genres.join(", ") : ""; color: Theme.dim; font.pixelSize: Theme.bodySmall; elide: Text.ElideRight }
            }
            // Play or Resume, Watched and Favourite.
            Column {
                visible: !!pg.item && pg.item.type !== "person"
                x: pg.side
                width: pg.column
                topPadding: 16
                spacing: 8
                Rectangle {
                    visible: !!pg.target && Theme.progress(pg.target) > 0
                    width: Math.min(420, parent.width)
                    height: 3
                    radius: 1.5
                    color: Qt.rgba(1, 1, 1, 0.15)
                    Rectangle { height: parent.height; radius: 1.5; color: Theme.accent; width: parent.width * Theme.progress(pg.target) }
                }
                Row {
                    spacing: 10
                    PillButton {
                        visible: !!pg.target
                        height: 48
                        pad: 26
                        icon: "play"
                        fontSize: Theme.bodyLarge
                        text: !pg.target ? "" : pg.target === pg.item ? Theme.playLabel(pg.target) : (Theme.episodeLabel(pg.target) + "  " + Theme.playLabel(pg.target)).trim()
                        onClicked: win.playVideo(pg.target)
                    }
                    HeaderButton {
                        visible: !!pg.target && Theme.userData(pg.target).positionMs > 0
                        anchors.verticalCenter: parent.verticalCenter
                        size: 48
                        iconSize: 22
                        icon: "replay"
                        onClicked: win.playVideo(pg.target, true)
                    }
                    PillButton {
                        anchors.verticalCenter: parent.verticalCenter
                        kind: "glass"
                        height: 48
                        icon: Theme.userData(pg.item).played ? "checkCircle" : "circle"
                        text: Theme.userData(pg.item).played ? "Watched" : "Mark watched"
                        onClicked: pg.setPlayed(!Theme.userData(pg.item).played)
                    }
                    PillButton {
                        anchors.verticalCenter: parent.verticalCenter
                        kind: "glass"
                        height: 48
                        icon: Theme.userData(pg.item).favorite ? "favorite" : "favoriteBorder"
                        text: Theme.userData(pg.item).favorite ? "Favourite" : "Add to favourites"
                        onClicked: pg.setFavorite(!Theme.userData(pg.item).favorite)
                    }
                }
            }
            // What it's about.
            Column {
                x: pg.side
                width: Math.min(pg.column, 820)
                topPadding: 18
                spacing: 6
                Text { visible: !!pg.item && !!pg.item.tagline; width: parent.width; text: pg.item ? pg.item.tagline || "" : ""; color: Theme.text; font.pixelSize: Theme.titleSmall; font.weight: Font.DemiBold; wrapMode: Text.WordWrap }
                Text {
                    visible: text !== ""
                    width: parent.width
                    text: pg.item ? pg.item.overview || "" : ""
                    color: Theme.dim
                    font.pixelSize: Theme.bodyMedium
                    lineHeight: 1.15
                    wrapMode: Text.WordWrap
                    maximumLineCount: pg.expanded ? 1000 : 4
                    elide: Text.ElideRight
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: pg.expanded = !pg.expanded }
                }
                Credit { label: "Directed by"; value: pg.people.filter(function(x) { return x.type === "Director" }).map(function(x) { return x.name }).join(", ") }
                Credit { label: "Written by"; value: pg.people.filter(function(x) { return x.type === "Writer" }).map(function(x) { return x.name }).join(", ") }
                Credit { label: "Studio"; value: pg.item && pg.item.studios ? pg.item.studios.join(", ") : "" }
            }
            // What's in the file (the tracks are chosen in the player).
            Column {
                readonly property var source: pg.item && Theme.isPlayable(pg.item) && pg.item.mediaSources && pg.item.mediaSources.length ? pg.item.mediaSources[0] : null
                readonly property var streams: source && source.streams ? source.streams : []
                function title(s) { return s.displayTitle || [s.language || "", String(s.codec || "").toUpperCase()].filter(function(x) { return x !== "" }).join(" · ") }
                visible: !!source
                x: pg.side
                width: pg.column
                topPadding: 12
                spacing: 2
                Credit { label: "Picture"; value: { var v = parent.streams.filter(function(s) { return s.kind === "video" }); return v.length ? parent.title(v[0]) : "" } }
                Credit {
                    label: "Sound"
                    value: {
                        var a = parent.streams.filter(function(s) { return s.kind === "audio" })
                        if (!a.length) return ""
                        var main = a.filter(function(s) { return s.default })[0] || a[0]
                        return parent.title(main) + (a.length > 1 ? "  (+" + (a.length - 1) + " more)" : "")
                    }
                }
                Credit { label: "Subtitles"; value: parent.streams.filter(function(s) { return s.kind === "subtitle" }).map(function(s) { return parent.title(s) }).join(", ") }
                Credit { label: "Versions"; value: pg.item && pg.item.mediaSources && pg.item.mediaSources.length > 1 ? String(pg.item.mediaSources.length) : "" }
            }
            // A show's seasons and episodes.
            Item {
                visible: !!pg.item && pg.item.type === "series" && pg.seasons.length > 0
                width: parent.width
                height: visible ? 64 : 0
                Text {
                    visible: pg.seasons.length === 1
                    x: pg.side
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 10
                    text: pg.seasons.length ? pg.seasons[0].name || "" : ""
                    color: Theme.text
                    font.pixelSize: Theme.titleMedium
                    font.weight: Font.DemiBold
                }
                ChipRow {
                    visible: pg.seasons.length > 1
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom; bottomMargin: 6 }
                    leftMargin: pg.side
                    rightMargin: pg.side
                    height: 38
                    model: pg.seasons
                    current: { for (var i = 0; i < pg.seasons.length; i++) if (pg.seasons[i].id === pg.season) return i; return -1 }
                    // The phone's season chips: the chosen one filled white, the others on the surface colour.
                    delegate: Item {
                        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
                        readonly property bool chosen: modelData.id === pg.season
                        width: seasonName.implicitWidth + 32
                        height: 36
                        Rectangle {
                            anchors.fill: parent
                            radius: 18
                            color: parent.chosen ? Theme.accent : (seasonPress.containsMouse ? Qt.lighter(Theme.surfaceHigh, 1.25) : Theme.surfaceHigh)
                            Behavior on color { ColorAnimation { duration: 120 } }
                        }
                        Text {
                            id: seasonName
                            anchors.centerIn: parent
                            text: modelData.name || ""
                            color: parent.chosen ? Theme.accentInk : Theme.text
                            font.pixelSize: Theme.labelLarge
                            font.weight: Font.Medium
                        }
                        Press { id: seasonPress; pressScale: 0.95; onClicked: pg.chooseSeason(modelData.id) }
                    }
                }
            }
            Item {
                visible: pg.episodesLoading
                width: parent.width
                height: visible ? 70 : 0
                Spinner { anchors.centerIn: parent; size: 26 }
            }
            Repeater {
                model: pg.episodesLoading ? [] : pg.episodes
                EpisodeRow { x: pg.side - 8; width: pg.column + 16; item: modelData }
            }
            ItemRow { visible: !!pg.item && pg.item.type === "boxset" && pg.collection.length > 0; title: "In this collection"; items: pg.collection; onPicked: function(i) { win.openItem(i) } }
            ItemRow { visible: pg.personMovies.length > 0; title: "Movies"; items: pg.personMovies; onPicked: function(i) { win.openItem(i) } }
            ItemRow { visible: pg.personShows.length > 0; title: "Shows"; items: pg.personShows; onPicked: function(i) { win.openItem(i) } }
            ItemRow {
                title: "Cast and crew"
                items: pg.people
                itemHeight: 140
                delegate: PersonCard {
                    name: modelData.name || ""
                    role: modelData.role || modelData.type || ""
                    image: modelData.image || ""
                    onClicked: if (modelData.id) win.open("details", { accountId: pg.accountId, itemId: modelData.id })
                }
            }
            ItemRow { title: "More like this"; items: pg.similar; onPicked: function(i) { win.openItem(i) } }
        }
    }
    Spinner { anchors.centerIn: parent; visible: !pg.item && pg.error === ""; size: 32; stroke: 3 }
    Column {
        anchors.centerIn: parent
        visible: !pg.item && pg.error !== ""
        spacing: 10
        Text { anchors.horizontalCenter: parent.horizontalCenter; text: pg.error; color: Theme.error; font.pixelSize: Theme.bodyLarge }
        PillButton { anchors.horizontalCenter: parent.horizontalCenter; kind: "glass"; text: "Try again"; onClicked: pg.reload() }
    }
    // Back, over the art.
    HeaderButton {
        x: 16
        y: 12
        size: 40
        iconSize: 22
        icon: "back"
        tip: "Back"
        onArt: true
        onClicked: win.back()
    }
}
