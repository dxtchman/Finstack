import QtQuick
import QtQuick.Controls
import QtQuick.Window
import Qt5Compat.GraphicalEffects

// The window, laid out as the phone's tabs: the backdrop, the tab's header, search and sections, pages opened over
// the tabs, and floating at the bottom the mini player above the tab bar (Media, Music, Profile). Server setup first
// when there's no server yet. What floats is liquid glass over a blurred copy of the page under it.
ApplicationWindow {
    id: win
    width: dev.width || 1280; height: dev.height || 820
    minimumWidth: 900; minimumHeight: 600
    // Start options while working on the look (FIREFIN_DEV): {"hidden": true} keeps the window off the screen for
    // screenshots (and silent), and the rest picks the size, tab, section, a page, a song shown as playing, an open
    // menu or dialog, and clicks to try (see devOpen, devSong and the timers below).
    readonly property var dev: { try { return devOptions ? JSON.parse(devOptions) : ({}) } catch (e) { return ({}) } }
    visible: !dev.hidden
    title: "Firefin"
    color: Theme.base

    property var accounts: []
    property bool accountsLoaded: false
    property bool librariesLoaded: false   // the tabs are made once the libraries are known
    property var libraries: []
    property var music: ({})              // music.state
    property var musicSettings: ({})
    property var videoSettings: ({})
    property var musicStatus: ({})
    property var musicSync: null          // {done, total} while the music library is being copied
    property string musicSyncError: ""
    property int musicVersion: 0          // goes up after each copy of the library: the lists load again
    property bool refreshing: false
    property int refreshCount: 0          // goes up with Refresh: the Media pages load again
    property string tab: dev.tab || ""
    property bool barCompact: false       // scrolled down: the tab bar shows its icons only
    property string problem: ""

    readonly property var mediaLibraries: libraries.filter(function(l) { return l.tab === "movies_tv" })
    readonly property bool hasMusic: libraries.some(function(l) { return l.tab === "music" })
    readonly property string musicAccount: { for (var i = 0; i < libraries.length; i++) if (libraries[i].tab === "music") return libraries[i].accountId; return "" }
    readonly property string mediaAccount: { for (var i = 0; i < libraries.length; i++) if (libraries[i].tab === "movies_tv") return libraries[i].accountId; return accounts.length ? accounts[0].id : "" }
    readonly property var tabs: {
        var t = []
        if (mediaLibraries.length) t.push({ id: "media", title: "Media", icon: "tv" })
        if (hasMusic) t.push({ id: "music", title: "Music", icon: "music" })
        t.push({ id: "profile", title: "Profile", icon: "person" })
        return t
    }
    readonly property string currentTab: { for (var i = 0; i < tabs.length; i++) if (tabs[i].id === tab) return tab; return tabs.length ? tabs[0].id : "profile" }
    readonly property string currentTitle: { for (var i = 0; i < tabs.length; i++) if (tabs[i].id === currentTab) return tabs[i].title; return "" }

    // The pages over the tabs, the top one last.
    property var pageStack: []
    readonly property Item topPage: pageStack.length ? pageStack[pageStack.length - 1] : null
    readonly property string topKind: topPage ? topPage.kind : ""
    readonly property bool musicActive: !!(music && music.song)
    readonly property bool miniShown: (musicActive || !!elsewhere) && accounts.length > 0 && ["nowplaying", "queue", "djdeck"].indexOf(topKind) < 0

    // Connect: the user's other devices (connect.devices) and what plays on them.
    property var devices: []
    property real devicesAt: 0            // when they were told (positions move on from there)
    property string shownElsewhere: ""    // the device the mini player last showed playing elsewhere
    readonly property var otherDevices: devices.filter(function(d) { return !d.self })
    readonly property bool playingHere: !!(music && music.playing)
    // What plays on another device while nothing plays here: the mini player shows it. Paused there from here, it
    // stays (so it can be started again) until something plays here.
    readonly property var elsewhere: {
        if (playingHere) return null
        for (var i = 0; i < otherDevices.length; i++) if (otherDevices[i].playing && otherDevices[i].item) return otherDevices[i]
        for (var j = 0; j < otherDevices.length; j++)
            if (otherDevices[j].item && otherDevices[j].accountId + otherDevices[j].id === shownElsewhere) return otherDevices[j]
        return null
    }
    onPlayingHereChanged: if (playingHere) shownElsewhere = ""
    readonly property bool tabBarShown: accounts.length > 0 && pageStack.length === 0
    // Room a page leaves at its bottom for what floats over it.
    readonly property real bottomRoom: (tabBarShown ? 120 : 24) + (miniShown ? (tabBarShown ? 72 : 78) : 0)
    // What floating glass shows through it.
    readonly property Item glassSource: pageBlur

    // Ctrl+F: the tab showing puts the cursor in its search field.
    signal findRequested()

    // A tab's page scrolled by d (now at y): down shrinks the tab bar to its icons, up (or the top) brings it back.
    function scrolledBy(d, y) {
        if (y <= 8) barCompact = false
        else if (d > 6) barCompact = true
        else if (d < -6) barCompact = false
    }
    function say(text) { if (!text) return; problem = text; problemTimer.restart() }

    // Updates: what the core says (app.update.status: what's out, downloading, ready). A download that's ready is
    // put in the running AppImage's place straight away (core.stageUpdate); Restart to update then starts it.
    property var update: ({})
    property string updateStaged: ""      // the version now in the AppImage's place
    property string updateStaging: ""     // the version being put there
    property string updateProblem: ""     // why one couldn't be put there (the folder): the card links to the download
    property bool updateBanner: false     // the offer at the top of the window is showing
    readonly property bool updateReady: !!update.selfUpdate && update.state === "ready" && updateStaged !== "" && updateStaged === update.latest
    function showUpdate(s) {
        if (!s || typeof s !== "object") return
        update = s
        if (s.selfUpdate && s.state === "ready" && s.file && updateStaged !== s.latest && updateStaging !== s.latest && updateProblem === "") {
            updateStaging = s.latest
            core.stageUpdate(s.file, s.latest)
        }
        offerUpdate()
    }
    // Offered once a version (the core remembers): when it can be restarted into, or, where Firefin can't replace
    // itself, when it's out.
    function offerUpdate() {
        if (!update.offer || updateBanner || (update.selfUpdate && !updateReady && updateProblem === "")) return
        updateBanner = true
        core.call("app.update.offered", {}, function() {})
    }
    function checkUpdates() { core.call("app.update.check", {}, function(ok, r) { if (ok) showUpdate(r); else say(r.message) }) }
    function downloadUpdate() { core.call("app.update.download", {}, function(ok, r) { if (ok) showUpdate(r); else say(r.message) }) }
    function setAutoUpdate(on) {
        core.call("settings.set", { key: "updates.auto", value: on }, function() {
            core.call("app.update.status", {}, function(ok, r) { if (ok) showUpdate(r) })
        })
    }
    // {"update": {...}}: Updates as that status would show them (nothing is asked of GitHub while working on the
    // look); {"updateStaged": "0.1.9"} as put in place, {"updateBanner": true} with the offer showing.
    function startUpdates() {
        if (dev.update) {
            update = dev.update
            updateStaged = dev.updateStaged || ""
            updateProblem = dev.updateProblem || ""
            updateBanner = !!dev.updateBanner
            return
        }
        var s = core.startUpdates ? core.startUpdates() : null
        if (!s) { say("Couldn't start looking for updates"); return }
        if (s.updatedTo) say("Updated to Firefin " + s.updatedTo)
        showUpdate(s)
    }
    function loadLibraries(refresh) {
        core.call("libraries.list", { refresh: !!refresh }, function(ok, l) {
            if (ok) libraries = l.libraries || []
            Qt.callLater(function() { librariesLoaded = true })
        })
    }
    function refresh() {
        core.call("accounts.list", {}, function(ok, r) {
            accountsLoaded = true
            if (!ok) return
            accounts = r
            if (r.length === 0) return
            loadLibraries(false)
            core.call("music.state", {}, musicDone)
            core.call("music.settings.get", {}, function(ok4, s) { if (ok4) musicSettings = s })
            core.call("video.settings.get", {}, function(ok5, s) { if (ok5) videoSettings = s })
        })
    }
    // Refresh: the servers' libraries and home rows again; on Music, the library copy catches up.
    function refreshTab() {
        if (currentTab === "music") { syncMusic(false); return }
        refreshing = true
        core.call("libraries.list", { refresh: true }, function(ok, l) {
            refreshing = false
            if (ok) libraries = l.libraries || []
            refreshCount++
        })
    }
    function loadMusicStatus(then) {
        if (!musicAccount) return
        core.call("music.status", { accountId: musicAccount }, function(ok, r) {
            if (ok) musicStatus = r
            if (then) then(ok ? r : null)
        })
    }
    // Brings the music library's copy up to date (progress in musicSync).
    function syncMusic(full) {
        if (!musicAccount || musicSync) return
        musicSync = { done: 0, total: 0 }
        musicSyncError = ""
        core.call("music.sync", { accountId: musicAccount, full: !!full }, function(ok, r) {
            musicSync = null
            if (ok) {
                musicStatus = r
                musicVersion++
                core.call("music.sound.sync", { accountId: musicAccount }, function() {})
            } else musicSyncError = r.message || "The music library couldn't be copied"
        })
    }
    function setMusicSetting(key, value) {
        var p = {}
        p[key] = value
        var copy = JSON.parse(JSON.stringify(musicSettings || {}))
        copy[key] = value
        musicSettings = copy
        core.call("music.settings.set", p, function(ok, r) { if (ok) musicSettings = r; else say(r.message) })
    }
    function setVideoSetting(key, value) {
        var p = {}
        p[key] = value
        var copy = JSON.parse(JSON.stringify(videoSettings || {}))
        copy[key] = value
        videoSettings = copy
        core.call("video.settings.set", p, function(ok, r) { if (ok) videoSettings = r; else say(r.message) })
    }
    function setBackdrop(id) {
        Theme.backdrop = id
        core.call("settings.set", { key: "ui.backdrop", value: id }, function() {})
    }

    // ------------------------------------------------------------ playing

    function musicDone(ok, r) { if (ok) { if (!devMusic) music = r } else say(r.message) }
    // Plays songs by id, starting at one.
    function playIds(ids, startId, shuffle) {
        if (!ids || !ids.length) return
        var p = { accountId: musicAccount, ids: ids, shuffle: !!shuffle }
        if (startId) p.startId = startId
        core.call("music.play", p, musicDone)
    }
    function playWhich(which, startId, shuffle) {
        var p = { accountId: musicAccount, shuffle: !!shuffle }
        for (var k in which) p[k] = which[k]
        if (startId) p.startId = startId
        core.call("music.play", p, musicDone)
    }
    function queueIds(ids, next) {
        core.call("music.queue.add", { accountId: musicAccount, ids: ids, next: !!next }, function(ok, r) {
            if (ok) say(next ? "Plays next" : "Added to the queue"); else say(r.message)
        })
    }
    function queueWhich(which, next) {
        var p = { accountId: musicAccount, next: !!next }
        for (var k in which) p[k] = which[k]
        core.call("music.queue.add", p, function(ok, r) { if (ok) say("Added to the queue"); else say(r.message) })
    }
    function showDevices(list) {
        devices = list || []
        devicesAt = Date.now()
        if (!playingHere)
            for (var i = 0; i < otherDevices.length; i++)
                if (otherDevices[i].playing && otherDevices[i].item) { shownElsewhere = otherDevices[i].accountId + otherDevices[i].id; break }
    }
    // Where a device is in its song now.
    function devicePosition(d) {
        var pos = (d.positionMs || 0) + (d.playing ? Date.now() - devicesAt : 0)
        return d.durationMs > 0 ? Math.min(pos, d.durationMs) : pos
    }
    function openDevices() { devicesSheet.open() }
    function controlDevice(d, command, positionMs) {
        core.call("connect.control", { accountId: d.accountId, sessionId: d.id, command: command, positionMs: positionMs || 0 }, function(ok, r) {
            if (!ok) say(r.message)
        })
    }
    function toggleMusic() { core.call("music.toggle", {}, musicDone) }
    function nextSong() { core.call("music.next", {}, musicDone) }
    function previousSong() { core.call("music.previous", {}, musicDone) }
    // The whole library shuffled (up to 1000 songs picked at random).
    function shuffleLibrary() {
        core.call("music.songs", { accountId: musicAccount, sortBy: "random", limit: 1000 }, function(ok, r) {
            if (ok && r.items && r.items.length) playIds(r.items.map(function(s) { return s.id }), "", false)
            else if (!ok) say(r.message)
        })
    }
    function playVideo(item, fromStart) {
        if (dev.hidden) return  // never on the screen while working on the look
        videoWin.show()
        videoWin.raise()
        core.attachVideo(videoWin)
        var start = fromStart ? 0 : ((item.userData && item.userData.positionMs) || 0)
        core.call("video.open", { accountId: item.accountId || mediaAccount, itemId: item.id, startMs: start }, function(ok, r) {
            if (!ok) { say(r.message); videoWin.hide() }
        })
    }
    // A film or episode plays; a show plays its next episode.
    function play(item) {
        if (!item) return
        if (item.type === "series") {
            core.call("tv.nextUp", { accountId: item.accountId || mediaAccount, seriesId: item.id }, function(ok, r) {
                if (ok && r.item) playVideo(r.item); else openItem(item)
            })
        } else if (Theme.isPlayable(item)) playVideo(item)
        else openItem(item)
    }

    // ------------------------------------------------------------ pages

    // Where clicking an item goes: its details (a season opens its show at that season).
    function openItem(item) {
        if (!item) return
        if (item.type === "season" && item.seriesId) open("details", { accountId: item.accountId || mediaAccount, itemId: item.seriesId, season: item.id })
        else if (item.type === "folder" || (item.isFolder && item.type !== "series" && item.type !== "boxset" && item.type !== "season"))
            open("library", { accountId: item.accountId || mediaAccount, parentId: item.id, title: item.name || "" })
        else open("details", { accountId: item.accountId || mediaAccount, itemId: item.id })
    }
    function openAlbum(id) { if (id) open("album", { albumId: id }) }
    function openArtist(id) { if (id) open("artist", { artistId: id }) }
    function open(kind, props) {
        // The taste profile is part of Stats now (Sonic Adventure keeps its own page).
        if (kind === "taste" && !(props && props.mode === "adventure")) { kind = "stats"; props = { startAt: "taste" } }
        var comp = ({ album: albumPage, artist: artistPage, songs: songsPage, details: detailsPage, library: libraryPage,
                      queue: queuePage, nowplaying: nowPlayingPage, settings: settingsPage, genre: genrePage,
                      taste: tastePage, stats: statsPage, addserver: addServerPage, djdeck: djDeckPage })[kind]
        if (!comp) return
        menu.close()
        var shell = pageShell.createObject(pageHost, { kind: kind, props: props || {} })
        var content = comp.createObject(shell.holder, props || {})
        content.anchors.fill = shell.holder
        shell.content = content
        if (topPage) topPage.covered = true
        var s = pageStack.slice()
        s.push(shell)
        pageStack = s
        Qt.callLater(function() { shell.shown = true })
    }
    // Escape and the back buttons: the menu, then the top page.
    function back() {
        if (menu.isOpen) { menu.close(); return true }
        if (!pageStack.length) return false
        var s = pageStack.slice()
        var top = s.pop()
        pageStack = s
        if (s.length) s[s.length - 1].covered = false
        top.leave()
        return true
    }
    // Ctrl+1–3: a tab, from wherever.
    function goTab(i) {
        if (i >= tabs.length || accounts.length === 0) return
        closeAllPages()
        tab = tabs[i].id
    }
    function closeAllPages() {
        while (pageStack.length) back()
    }
    // A glass menu beside a point in the window: entries are {text, icon, chosen, action}.
    function showMenu(item, x, y, entries, alignRight) {
        var p = item ? item.mapToItem(win.contentItem, x, y) : Qt.point(x, y)
        menu.show(p.x, p.y, entries, alignRight !== false)
    }
    // A song's menu: queue it, go to its album or artist, like it, radio, leave it out.
    function songMenu(item, x, y, song, opts) {
        opts = opts || {}
        var e = []
        e.push({ text: "Play next", icon: "playNext", action: function() { queueIds([song.id], true) } })
        e.push({ text: "Add to queue", icon: "queue", action: function() { queueIds([song.id], false) } })
        if (song.albumId && opts.showAlbum !== false) e.push({ text: "Go to album", icon: "album", action: function() { openAlbum(song.albumId) } })
        var artistId = Theme.albumArtistId(song) || (song.artists && song.artists.length ? song.artists[0].id : "")
        if (artistId) e.push({ text: "Go to artist", icon: "person", action: function() { openArtist(artistId) } })
        var fav = !!(song.userData && song.userData.favorite)
        e.push({ text: fav ? "Remove from favorites" : "Add to favorites", icon: fav ? "favorite" : "favoriteBorder", action: function() {
            core.call("music.setFavorite", { accountId: musicAccount, id: song.id, favorite: !fav }, function(ok, r) {
                if (ok) { if (!song.userData) song.userData = {}; song.userData.favorite = !fav; say(fav ? "Removed from favorites" : "Added to favorites") }
                else say(r.message)
            })
        } })
        e.push({ text: "Add to playlist…", icon: "playlistAdd", action: function() { playlistPicker.pick([song.id]) } })
        e.push({ text: "Send to DJ Deck", icon: "djdeck", action: function() { sendToDeck(song) } })
        e.push({ text: "Song radio", icon: "radio", action: function() { openRadio(song, "music.radio") } })
        e.push({ text: "Sonic radio", icon: "sonic", action: function() { openRadio(song, "music.sonicRadio") } })
        e.push({ text: "Instant mix", icon: "sparkle", action: function() { openRadio(song, "music.instantMix") } })
        e.push({ text: "Don't play this song", icon: "block", action: function() { blockSong(song, false) } })
        e.push({ text: "Don't play this artist", icon: "block", action: function() { blockSong(song, true) } })
        if (opts.onRemove) e.push({ text: "Remove from this playlist", icon: "removeCircle", action: opts.onRemove })
        showMenu(item, x, y, e, true)
    }
    // Send to DJ Deck: onto the DJ Deck's list (and a deck that's free), and the deck opens.
    function sendToDeck(song) {
        core.call("dj.deck.send", { accountId: musicAccount, ids: [song.id] }, function(ok, r) {
            if (!ok) { say(r.message); return }
            say(r.message)
            if (topKind !== "djdeck") open("djdeck", {})
        })
    }
    // Song radio, Sonic radio or the server's Instant mix for a song, as a page of songs.
    function openRadio(song, method) {
        var title = method === "music.instantMix" ? "Instant mix" : method === "music.sonicRadio" ? song.name + " sonic radio" : song.name + " radio"
        var sub = method === "music.instantMix" ? "From your server, like " + song.name : method === "music.sonicRadio" ? "Songs that sound like " + song.name : "Songs like " + song.name
        open("songs", { fetch: method, fetchId: song.id, title: title, subtitle: sub, covers: [Theme.image(song)] })
    }
    // Leaves a song or its artist out of every mix and song radio (undone in the taste profile, on Stats).
    function blockSong(song, artist) {
        var name = artist ? Theme.artistOf(song).split(", ")[0] : song.name
        core.call("music.block", { accountId: musicAccount, kind: artist ? "artist" : "song", id: artist ? name : song.id, name: name }, function(ok, r) {
            if (ok) { say(artist ? name + " won't play in your mixes" : "That song won't play in your mixes"); musicVersion++ } else say(r.message)
        })
    }

    // ------------------------------------------------------------ where you were

    // The tab, each tab's section and the page on top, kept as the setting ui.place as they change and opened again
    // at the next start. While working on the look (FIREFIN_DEV) only {"restore": true} reads it, and nothing's kept.
    property var place: ({})
    property string musicSection: ""      // the Music tab's section (it tells us as it changes)
    property string mediaSection: ""      // the Media tab's: "home" or a library
    property bool placeReady: false       // what was saved has been opened again: from now on, changes are kept
    readonly property bool keepPlace: !dev.hidden && !dev.tab && !dev.page
    // The page that can be opened again from its ids: the top one (under the player or the queue), or none.
    function placeNow() {
        var p = { tab: currentTab, musicSection: musicSection, mediaSection: mediaSection }
        for (var i = pageStack.length - 1; i >= 0; i--) {
            var k = pageStack[i].kind, pr = pageStack[i].props || {}, keep = null
            if (k === "album") keep = { kind: k, albumId: pr.albumId || "" }
            else if (k === "artist") keep = { kind: k, artistId: pr.artistId || "" }
            else if (k === "genre") keep = { kind: k, family: pr.family || "", genre: pr.genre || "" }
            else if (k === "library") keep = { kind: k, accountId: pr.accountId || "", parentId: pr.parentId || "", title: pr.title || "" }
            else if (k === "details") keep = { kind: k, accountId: pr.accountId || "", itemId: pr.itemId || "", season: pr.season || "" }
            else if (k === "settings") keep = { kind: k, which: pr.which || "" }
            else if (k === "stats") keep = { kind: k }
            else if (k === "songs" && pr.playlistId) keep = { kind: "playlist", playlistId: pr.playlistId, title: pr.title || "" }
            if (keep) { p.page = keep; break }
            if (k !== "nowplaying" && k !== "queue") break
        }
        return p
    }
    function savePlace() { if (placeReady && keepPlace) placeTimer.restart() }
    Timer { id: placeTimer; interval: 400; onTriggered: core.call("settings.set", { key: "ui.place", value: win.placeNow() }, function() {}) }
    // Once the libraries are known: the page that was on top.
    function restorePlace() {
        if (placeReady) return
        placeReady = true
        var pg = place.page
        if (!pg || !pg.kind || accounts.length === 0 || pageStack.length) return
        var forMusic = ["album", "artist", "genre", "stats", "playlist"].indexOf(pg.kind) >= 0
        if (forMusic && !musicAccount) return
        if (pg.kind === "album" && pg.albumId) openAlbum(pg.albumId)
        else if (pg.kind === "artist" && pg.artistId) openArtist(pg.artistId)
        else if (pg.kind === "genre" && pg.family) open("genre", { family: pg.family, genre: pg.genre || "" })
        else if (pg.kind === "library" && pg.parentId) open("library", { accountId: pg.accountId || mediaAccount, parentId: pg.parentId, title: pg.title || "" })
        else if (pg.kind === "details" && pg.itemId) open("details", { accountId: pg.accountId || mediaAccount, itemId: pg.itemId, season: pg.season || "" })
        else if (pg.kind === "settings" && (pg.which === "music" || pg.which === "media")) open("settings", { which: pg.which })
        else if (pg.kind === "stats") open("stats", {})
        else if (pg.kind === "playlist" && pg.playlistId) open("songs", { playlistId: pg.playlistId, title: pg.title || "" })
    }
    onLibrariesLoadedChanged: if (librariesLoaded) Qt.callLater(restorePlace)
    onPageStackChanged: savePlace()
    onMusicSectionChanged: savePlace()
    onMediaSectionChanged: savePlace()

    Component.onCompleted: {
        // Working on the look (off the screen): nothing is ever heard, whatever gets clicked.
        if (dev.hidden) core.callNow("music.settings.set", { volume: 0 })
        var b = core.callNow("settings.get", { key: "ui.backdrop", default: "jellyfin" })
        if (b) Theme.backdrop = b
        if (dev.backdrop) Theme.backdrop = dev.backdrop
        // The DJ card's colours, from the theme.
        var glass = core.callNow("themes.get", { id: "glass" })
        if (glass && glass.gradients && glass.gradients.dj && glass.gradients.dj.colors && glass.gradients.dj.colors.length >= 2)
            Theme.djColors = glass.gradients.dj.colors
        if (keepPlace || dev.restore) {
            var saved = core.callNow("settings.get", { key: "ui.place", default: {} })
            if (saved && typeof saved === "object") place = saved
            if (place.tab && !dev.tab) tab = place.tab
            // Kept as they were for a tab not opened this time.
            musicSection = place.musicSection || ""
            mediaSection = place.mediaSection || ""
        } else placeReady = true
        refresh()
        startUpdates()
        // Other devices can see and control this computer, and their list stays fresh (not while working on the look:
        // that's a copy of someone's data, and the real computer is the one they control).
        if (!dev.hidden) {
            core.call("connect.listen", { on: true }, function() {})
            core.call("connect.watch", { on: true }, function() {})
            core.call("connect.devices", {}, function(ok, r) { if (ok) showDevices(r.devices) })
        }
    }
    onVisibilityChanged: if (!dev.hidden) core.call("connect.watch", { on: visibility !== Window.Minimized && visibility !== Window.Hidden }, function() {})
    onCurrentTabChanged: { barCompact = false; savePlace() }
    onAccountsChanged: if (accounts.length === 0) { pageStack.forEach(function(p) { p.destroy() }); pageStack = [] }
    // The start options' page, once there's something to show.
    property bool devPageOpened: false
    function devOpen() {
        if (devPageOpened || !dev.page || !libraries.length) return
        devPageOpened = true
        if (dev.page === "nowplaying" || dev.page === "queue") { open(dev.page, {}); if (dev.lyrics) Qt.callLater(function() { topPage.content.showLyrics = true }) }
        else if (dev.page === "taste") open("taste", { mode: dev.mode || "" })
        else if (dev.page === "djdeck") open("djdeck", {})
        else if (dev.page === "stats") open("stats", { startAt: dev.startAt || "" })
        else if (dev.page === "genre") open("genre", { family: "rock", genre: "Rock" })
        else if (dev.page === "settings") open("settings", { which: currentTab })
        else if (dev.page === "album" || dev.page === "artist") {
            core.call(dev.page === "album" ? "music.albums" : "music.artists", { accountId: musicAccount, start: dev.index || 0, limit: 1, sortBy: "name" }, function(ok, r) {
                if (ok && r.items && r.items.length) { if (dev.page === "album") openAlbum(r.items[0].id); else openArtist(r.items[0].id) }
            })
        } else if (dev.page === "details") {
            core.call("home.rows", { tab: "movies_tv", cached: true }, function(ok, r) {
                if (!ok) return
                for (var i = 0; i < r.rows.length; i++) {
                    var items = r.rows[i].items || []
                    if (items.length > (dev.index || 0) && (!dev.type || items[dev.index || 0].type === dev.type)) { openItem(items[dev.index || 0]); return }
                }
            })
        } else if (dev.page === "library" && mediaLibraries.length) {
            var l = mediaLibraries[0]
            open("library", { accountId: l.accountId, parentId: l.id, title: l.name })
        }
    }
    onLibrariesChanged: { Qt.callLater(devOpen); Qt.callLater(devSong); Qt.callLater(devRemote) }
    // {"remote": true}: other devices, one playing (nothing is asked of the servers), to see Connect's look;
    // {"sheet": true} opens the devices sheet too.
    function devRemote() {
        if (!dev.remote || devicesAt || !musicAccount) return
        core.call("music.songs", { accountId: musicAccount, sortBy: "name", start: dev.remote === true ? 7 : dev.remote, limit: 2 }, function(ok, r) {
            if (!ok || !r.items || r.items.length < 2) return
            var a = r.items[0], b = r.items[1]
            showDevices([
                { id: "", self: true, name: "This computer", kind: "computer", canControl: true, canPlay: true, item: null, playing: false },
                { id: "s1", accountId: musicAccount, name: "Galaxy S25 Ultra", client: "Firefin", kind: "phone", canControl: true,
                  canPlay: true, item: a, playing: true, positionMs: 61000, durationMs: a.runtimeMs || 200000 },
                { id: "s2", accountId: musicAccount, name: "Living room", client: "Jellyfin Android TV", kind: "tv", canControl: true,
                  canPlay: true, item: null, playing: false },
                { id: "s3", accountId: musicAccount, name: "fedora", client: "Sonicwave", kind: "computer", canControl: false,
                  item: b, playing: false, paused: true, positionMs: 30000, durationMs: b.runtimeMs || 200000 }
            ])
            if (dev.sheet) devicesSheet.open()
        })
    }
    // {"song": n}: shows the nth song as playing (nothing plays: the screens only), to see the player's look.
    property var devMusic: null
    function devSong() {
        if (dev.song === undefined || devMusic || !musicAccount) return
        core.call("music.songs", { accountId: musicAccount, sortBy: "name", start: dev.song, limit: 1 }, function(ok, r) {
            if (!ok || !r.items || !r.items.length) return
            var s = r.items[0]
            devMusic = { song: s, playing: true, positionMs: Math.round((s.runtimeMs || 200000) * 0.38), durationMs: s.runtimeMs || 200000,
                         hasNext: true, volume: 0.8, repeat: "off", shuffle: false, format: "FLAC 16-bit 44.1 kHz", speed: 1, pitch: 1 }
            music = devMusic
        })
    }
    // {"clicks": [[x, y, ms], ...]}: clicks at those points, one after the other, to try things out.
    property int devClick: 0
    function clickAt(item, x, y) {
        var best = null
        var walk = function(it) {
            if (!it.visible || it.opacity <= 0) return
            var p = it.mapFromItem(win.contentItem, x, y)
            var inside = p.x >= 0 && p.y >= 0 && p.x < it.width && p.y < it.height
            if (inside && it.enabled && typeof it.clicked === "function" && it.hasOwnProperty("pressed")) best = it
            var kids = it.children
            for (var i = 0; i < kids.length; i++) walk(kids[i])
        }
        walk(item)
        if (best) best.clicked(null)
        return best
    }
    Timer {
        running: !!win.dev.clicks && win.librariesLoaded && win.devClick < win.dev.clicks.length
        interval: win.dev.clicks && win.devClick < win.dev.clicks.length ? (win.dev.clicks[win.devClick][2] || 1500) : 1000
        onTriggered: {
            var c = win.dev.clicks[win.devClick]
            var hit = win.clickAt(win.contentItem, c[0], c[1])
            console.warn("click", c[0], c[1], hit ? "hit" : "missed")
            win.devClick++
        }
    }
    // {"dialog": true}: the playlist picker, open.
    Timer { running: !!win.dev.dialog && win.librariesLoaded; interval: 2500; onTriggered: playlistPicker.pick([]) }
    // {"menu": true}: the title's menu of tabs, open.
    Timer { running: !!win.dev.menu && win.librariesLoaded; interval: 2500; onTriggered: header.menu() }


    Timer { id: problemTimer; interval: 5000; onTriggered: problem = "" }
    Connections {
        target: core
        function onEvent(type, data) {
            if (type === "music.state") { if (!devMusic) music = data }
            else if (type === "music.sync" && musicSync) musicSync = { done: data.done || 0, total: data.total || 0 }
            else if (type === "music.error" && data && data.message) say(data.message)
            else if (type === "video.error" && data && data.message) say(data.message)
            else if (type === "video.state" && data && data.ended) videoWin.hide()
            // The DJ's line in your PC's voice: the core plays it, the music turned down while it talks.
            else if (type === "music.dj.say" && data && data.wav) core.call("music.dj.play", { wav: data.wav, duck: true })
            else if (type === "connect.devices" && data && !dev.remote) showDevices(data.devices)
            else if (type === "app.update" && !dev.update) showUpdate(data)
            // Another device sent a film or an episode here.
            else if (type === "connect.playVideo" && data) playVideo({ id: data.itemId, accountId: data.accountId, userData: { positionMs: data.startMs || 0 } })
        }
    }

    // The new AppImage is in place (or why it isn't).
    Connections {
        target: core
        ignoreUnknownSignals: true
        function onUpdateStaged(ok, version, why, unusable) {
            updateStaging = ""
            if (ok) {
                updateStaged = version
                offerUpdate()
            } else if (unusable) {
                // The download isn't what it should be: the core throws it away and says so.
                core.call("app.update.discard", { why: why }, function(done, r) { if (done) showUpdate(r) })
            } else {
                updateProblem = why
                offerUpdate()
            }
        }
    }

    // ------------------------------------------------------------ what's drawn

    // The page: everything the floating glass shows through it.
    Item {
        id: page
        anchors.fill: parent
        Backdrop { anchors.fill: parent; cover: Theme.image(music ? music.song : null) }

        Loader {
            anchors.fill: parent
            active: win.accountsLoaded && win.accounts.length === 0
            sourceComponent: ServerSetup { onDone: win.refresh() }
        }

        // The tabs (each made the first time it's shown, then kept: it stays where it was scrolled to).
        Item {
            id: tabsArea
            anchors.fill: parent
            property bool covered: win.pageStack.length > 0
            visible: win.accounts.length > 0 && opacity > 0
            opacity: covered ? 0 : 1
            Behavior on opacity { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
            Header {
                id: header
                anchors { left: parent.left; right: parent.right; top: parent.top }
                title: win.currentTitle
                showSettings: win.currentTab !== "profile"
                showRefresh: win.currentTab !== "profile"
                showStats: win.currentTab === "music" && win.musicAccount !== ""
                showDeck: win.currentTab === "music" && win.musicAccount !== ""
                refreshing: win.currentTab === "music" ? !!win.musicSync : win.refreshing
                onMenu: win.showMenu(header, 16, header.height - 2, win.tabs.map(function(t) {
                    return { text: t.title, icon: t.icon, chosen: t.id === win.currentTab, action: function() { win.tab = t.id } }
                }), false)
                onSettings: win.open("settings", { which: win.currentTab })
                onRefresh: win.refreshTab()
                onStats: win.open("stats", {})
                onDeck: win.open("djdeck", {})
            }
            Item {
                id: tabBody
                anchors { left: parent.left; right: parent.right; top: header.bottom; bottom: parent.bottom }
                TabSlot { tabId: "media"; sourceComponent: mediaTab }
                TabSlot { tabId: "music"; sourceComponent: musicTab }
                TabSlot { tabId: "profile"; sourceComponent: profileTab }
            }
        }
        Item { id: pageHost; anchors.fill: parent }
    }

    component TabSlot: Loader {
        property string tabId
        property bool chosen: win.currentTab === tabId
        anchors.fill: parent
        active: win.librariesLoaded && (chosen || item !== null)
        visible: opacity > 0
        opacity: chosen ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 180 } }
    }
    Component { id: mediaTab; MediaTab {} }
    Component { id: musicTab; MusicTab {} }
    Component { id: profileTab; ProfileTab {} }

    Component { id: pageShell; PageShell {} }
    Component { id: albumPage; AlbumPage {} }
    Component { id: artistPage; ArtistPage {} }
    Component { id: songsPage; SongsPage {} }
    Component { id: genrePage; GenrePage {} }
    Component { id: detailsPage; DetailsPage {} }
    Component { id: libraryPage; LibraryPage {} }
    Component { id: queuePage; QueuePage {} }
    Component { id: nowPlayingPage; NowPlaying {} }
    Component { id: settingsPage; TabSettings {} }
    Component { id: tastePage; TastePage {} }
    Component { id: statsPage; StatsPage {} }
    Component { id: addServerPage; AddServerPage {} }
    Component { id: djDeckPage; DjDeck {} }

    // A blurred copy of the page, for the floating glass. Usually only the band at the bottom where the mini player
    // and the tab bar float is copied (scrolling stays light); the whole page while a menu, dialog, message or the
    // letter scrubber's bubble is showing.
    property int openDialogs: 0
    property bool scrubbing: false
    readonly property bool glassEverywhere: menu.isOpen || menu.visible || openDialogs > 0 || scrubbing || toast.visible || updateOffer.visible
    readonly property rect glassBand: {
        if (glassEverywhere || !(miniShown || tabBarShown)) return Qt.rect(0, 0, page.width, page.height)
        var top = Math.max(0, floating.y - 48)
        return Qt.rect(0, top, page.width, Math.max(1, page.height - top))
    }
    ShaderEffectSource {
        id: pageTex
        width: win.glassBand.width
        height: win.glassBand.height
        visible: false
        sourceItem: page
        sourceRect: win.glassBand
        live: win.miniShown || win.tabBarShown || win.glassEverywhere
        textureSize: Qt.size(Math.max(1, Math.round(win.glassBand.width / 2)), Math.max(1, Math.round(win.glassBand.height / 2)))
    }
    FastBlur {
        id: pageBlur
        x: win.glassBand.x
        y: win.glassBand.y
        width: win.glassBand.width
        height: win.glassBand.height
        source: pageTex
        radius: 56
        visible: false
    }

    // Floating at the bottom: the mini player above the tab bar, the same width.
    Column {
        id: floating
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: win.tabBarShown ? 10 : 8
        width: Math.min(Theme.barMaxWidth, win.width - 32)
        spacing: 10
        MiniPlayer {
            width: parent.width
            visible: win.miniShown
            height: win.barCompact && win.tabBarShown ? Theme.barHeightCompact : Theme.barHeight
            Behavior on height { SpringAnimation { spring: 5; damping: 0.4; epsilon: 0.2 } }
        }
        GlassTabBar {
            width: parent.width
            visible: win.tabBarShown
            compact: win.barCompact
        }
    }

    // A problem, at the top for a few seconds.
    FloatingGlass {
        id: toast
        source: win.glassSource
        anchors.horizontalCenter: parent.horizontalCenter
        y: win.problem !== "" ? 18 : -height - 20
        Behavior on y { SpringAnimation { spring: 4; damping: 0.45; epsilon: 0.3 } }
        visible: y > -height - 10
        width: Math.min(win.width - 48, toastText.implicitWidth + 44)
        height: Math.max(44, toastText.implicitHeight + 22)
        tintAlpha: 0.4
        property string shown: ""
        Connections { target: win; function onProblemChanged() { if (win.problem !== "") toast.shown = win.problem } }
        Text {
            id: toastText
            anchors.centerIn: parent
            width: Math.min(implicitWidth, win.width - 88)
            text: toast.shown
            color: Theme.text
            font.pixelSize: Theme.bodyMedium
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
        }
        MouseArea { anchors.fill: parent; onClicked: win.problem = "" }
    }

    UpdateBanner { id: updateOffer }
    // {"update": {...}} before any server is signed in (CI's start check): Profile's Updates card is made all the
    // same, off the screen, so a mistake in it shows there too.
    Loader {
        active: !!win.dev.update && win.accountsLoaded && win.accounts.length === 0
        width: 600
        visible: false
        sourceComponent: Component { UpdatesCard {} }
    }

    GlassMenu { id: menu; anchors.fill: parent; source: win.glassSource }
    PlaylistPicker { id: playlistPicker }
    DevicesSheet { id: devicesSheet }

    // Keys: Escape goes back, Space plays and pauses (when not typing), Ctrl+F finds.
    readonly property bool typing: !!activeFocusItem && activeFocusItem.hasOwnProperty("cursorPosition")
    // Escape: a menu or dialog closes, then a text box lets go, then the page goes back.
    property Item openDialog: null
    Shortcut {
        sequence: "Escape"
        onActivated: {
            if (menu.isOpen) menu.close()
            else if (win.openDialog && win.openDialog.isOpen) win.openDialog.close()
            else if (win.typing) win.contentItem.forceActiveFocus()
            else win.back()
        }
    }
    Shortcut { sequence: "Back"; onActivated: win.back() }
    // Not on the DJ Deck: its keys are the decks' (Space puts the crossfader in the middle there).
    Shortcut { sequence: "Space"; enabled: !win.typing && win.musicActive && win.topKind !== "djdeck"; onActivated: win.toggleMusic() }
    Shortcut { sequence: StandardKey.Find; onActivated: { win.closeAllPages(); win.findRequested() } }
    Shortcut { sequence: "Ctrl+1"; onActivated: win.goTab(0) }
    Shortcut { sequence: "Ctrl+2"; onActivated: win.goTab(1) }
    Shortcut { sequence: "Ctrl+3"; onActivated: win.goTab(2) }
    Shortcut { sequence: "Ctrl+,"; enabled: win.accounts.length > 0 && win.currentTab !== "profile" && win.topKind !== "settings"; onActivated: win.open("settings", { which: win.currentTab }) }
    Shortcut { sequence: "Ctrl+Right"; enabled: win.musicActive && win.topKind !== "djdeck"; onActivated: win.nextSong() }
    Shortcut { sequence: "Ctrl+Left"; enabled: win.musicActive && win.topKind !== "djdeck"; onActivated: win.previousSong() }

    // Films and shows play in their own window, handed to the player.
    Window {
        id: videoWin
        width: 1280; height: 720
        title: "Firefin"
        color: "black"
        onClosing: core.call("video.stop", {}, function() {})
        onWidthChanged: if (visible) core.attachVideo(videoWin)
        onHeightChanged: if (visible) core.attachVideo(videoWin)
        Item {
            anchors.fill: parent
            focus: true
            Keys.onSpacePressed: core.call("video.toggle", {}, function() {})
            Keys.onEscapePressed: { if (videoWin.visibility === Window.FullScreen) videoWin.showNormal(); else videoWin.close() }
            Keys.onPressed: function(e) {
                if (e.key === Qt.Key_F) videoWin.visibility = videoWin.visibility === Window.FullScreen ? Window.Windowed : Window.FullScreen
                else if (e.key === Qt.Key_Right) core.call("video.seek", { offsetMs: 10000 }, function() {})
                else if (e.key === Qt.Key_Left) core.call("video.seek", { offsetMs: -10000 }, function() {})
            }
        }
    }
}
