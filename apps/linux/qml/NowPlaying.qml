import QtQuick
import QtQuick.Controls
import Qt5Compat.GraphicalEffects

// Now playing, as the phone has it (and Sonicwave before it): over the cover's own blurred colours, where it's
// playing from, the record (it turns while the song plays, with the visualizer's ring of bars around it; click it for
// the square cover, hold it to turn the visualizer off), Sing and the DJ either side (Switch It Up while the DJ is
// on), the line being sung, the song in its colours, like and leave out, the waveform moving with the music (or the
// glass slider) to seek, the controls with waves round the play button, and the tools along the bottom. A wide window
// puts the record beside the rest. While it shows and music plays, the screen doesn't sleep (a setting).
Item {
    id: np
    readonly property var m: win.music || ({})
    readonly property var song: m.song || null
    readonly property bool live: !!(song && song.radio)
    property real position: m.positionMs || 0
    onMChanged: if (!seeking) position = m.positionMs || 0
    property bool seeking: false
    property real seekTo: 0
    property bool showLyrics: false
    readonly property bool disc: !win.musicSettings || win.musicSettings.discArt !== false
    readonly property bool pulse: !win.musicSettings || win.musicSettings.vizPulse !== false
    property var colors: []
    // The song's own colours (Sonicwave's song gradient: music.palette "song") for the waveform and the rings.
    property var songColors: []
    readonly property var tones: songColors.length >= 3 ? songColors : [main, second, third]
    property var lyrics: []
    property bool timed: false
    property string lyricsSource: ""
    property var bars: null
    property var prevBars: null          // the song before's, for a blend
    property bool liked: false
    // The music, read once for everything here that moves with it (music.viz, about 30 times a second).
    property var levels: []
    property real bass: 0
    property var blend: null
    property bool vizStill: true
    property int vizFrame: 0
    readonly property bool blending: !!(blend && blend.toEntryId && blend.toEntryId === m.entryId && prevBars)
    // After a seek, where you let go shows until the song is there (at most 2.5 s).
    property real pending: -1
    onPositionChanged: if (pending >= 0 && Math.abs(position - pending) < 1500) pending = -1
    Timer { id: pendingTimer; interval: 2500; onTriggered: np.pending = -1 }
    // The screen doesn't sleep while this shows and music plays (Settings: Keep the screen on).
    readonly property bool keepAwake: np.visible && !!np.m.playing && (!win.musicSettings || win.musicSettings.keepScreenOn !== false)
    onKeepAwakeChanged: if (core.keepAwake) core.keepAwake(keepAwake)
    Component.onDestruction: if (core.keepAwake) core.keepAwake(false)
    readonly property color main: colors.length ? colors[0] : Theme.accent
    readonly property color second: colors.length > 1 ? colors[1] : main
    readonly property color third: colors.length > 2 ? colors[2] : second
    readonly property real shown: seeking ? seekTo : pending >= 0 ? pending : position
    readonly property int currentLine: { if (!timed) return -1; var c = -1; for (var i = 0; i < lyrics.length; i++) if (lyrics[i].timeMs >= 0 && lyrics[i].timeMs <= position) c = i; return c }
    readonly property bool wide: width >= 1040
    readonly property string radioMode: (win.musicSettings && win.musicSettings.radioMode) || "off"
    readonly property string repeatMode: m.repeat || "off"
    readonly property bool radioOn: radioMode !== "off" && repeatMode === "off"
    readonly property string account: win.musicAccount

    Timer {
        interval: 200; repeat: true; running: np.visible && !!np.m.playing && !np.live
        onTriggered: np.position = Math.min(np.position + 200 * (np.m.speed || 1), np.m.durationMs || np.position + 200)
    }
    Timer {
        interval: 1000; repeat: true; running: np.visible && !!np.m.playing && np.live
        onTriggered: np.position += 1000
    }
    // The music for the waveform, the ring round the cover and the play button: while playing, then until it settles.
    Timer {
        interval: 33; repeat: true; running: np.visible && !!np.song && (!!np.m.playing || !np.vizStill)
        onTriggered: core.call("music.viz", {}, function(ok, r) {
            if (!ok) { np.vizStill = true; return }
            np.levels = r.levels || []
            np.bass = r.bass || 0
            np.blend = r.blend || null
            np.vizStill = !!r.still && !r.blend
            np.vizFrame++
        })
    }
    onSongChanged: songExtras()
    Component.onCompleted: { core.call("music.state", {}, win.musicDone); songExtras() }
    property string extrasFor: ""
    function songExtras() {
        if (!song || song.id === extrasFor) return
        extrasFor = song.id
        liked = !!(song.userData && song.userData.favorite)
        lyrics = []
        timed = false
        lyricsSource = ""
        prevBars = bars
        bars = null
        var id = song.id
        if (!live) {
            core.call("music.waveform", { accountId: account, id: id }, function(ok, r) { if (ok && np.extrasFor === id) np.bars = r.shaped || r.bars || null })
            core.call("music.lyrics", { accountId: account, id: id }, function(ok, r) {
                if (!ok || np.extrasFor !== id) return
                np.lyrics = r.lines || []
                np.timed = !!r.timed
                np.lyricsSource = r.source || ""
            })
        }
        var url = Theme.image(song)
        if (url) { if (sampler.isImageLoaded(url)) sampler.sample(url); else sampler.loadImage(url) }
        else colors = []
    }
    function seek(ms) { pending = ms; pendingTimer.restart(); core.call("music.seek", { positionMs: Math.round(ms) }, win.musicDone) }
    function switchUp() {
        if (switching) return
        switching = true
        core.call("music.dj.switch", {}, function(ok, r) { np.switching = false; win.musicDone(ok, r) })
    }
    property bool switching: false
    function togglePulse() {
        win.setMusicSetting("vizPulse", !pulse)
        win.say(pulse ? "Cover and play button visualizer off" : "Cover and play button visualizer on")
    }
    // What the waveform says during a blend: "Automix • Bass swap", or "Crossfade" when the beats weren't matched.
    function blendLabel(b) {
        if (!b) return ""
        if (b.beatMatched === false) return "Crossfade"
        var names = { bassswap: "Bass swap", filter: "Filter sweep", echo: "Echo out" }
        return "Automix • " + (names[b.style] || "Smooth blend")
    }
    function along(f) {
        var stops = [main, second, third]
        var x = Math.max(0, Math.min(1, f)) * 2, i = Math.min(1, Math.floor(x)), t = x - i
        var a = stops[i], b = stops[i + 1]
        return Qt.rgba(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, 1)
    }
    function cycleRepeat() {
        var next = repeatMode === "off" ? "all" : repeatMode === "all" ? "one" : "off"
        core.call("music.setRepeat", { mode: next }, win.musicDone)
    }
    function radioMenu(item, x, y) {
        var e = Theme.radioModes.map(function(r) {
            return { text: r[1], icon: Theme.radioIcon(r[0]), chosen: r[0] === np.radioMode, action: function() {
                win.setMusicSetting("radioMode", r[0])
                if (r[0] !== "off" && np.repeatMode !== "off") core.call("music.setRepeat", { mode: "off" }, win.musicDone)
            } }
        })
        if (np.song) {
            e.push({ text: "Song radio from this song", icon: "radio", action: function() { win.openRadio(np.song, "music.radio") } })
            e.push({ text: "Sonic radio from this song", icon: "sonic", action: function() { win.openRadio(np.song, "music.sonicRadio") } })
        }
        win.showMenu(item, x, y, e, true)
    }
    function artistId() { return Theme.albumArtistId(song) || (song && song.artists && song.artists.length ? song.artists[0].id || "" : "") }

    // Behind it all, whatever the backdrop: the cover, large and blurred, dimmed so the words stay clear.
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.rgba(Theme.base.r + (np.main.r - Theme.base.r) * 0.35, Theme.base.g + (np.main.g - Theme.base.g) * 0.35, Theme.base.b + (np.main.b - Theme.base.b) * 0.35, 1) }
            GradientStop { position: 1; color: Theme.base }
        }
    }
    Item {
        anchors.fill: parent
        clip: true
        Image {
            id: blurArt
            anchors.centerIn: parent
            width: parent.width * 1.8
            height: parent.height * 1.8
            source: Theme.image(np.song)
            fillMode: Image.PreserveAspectCrop
            sourceSize.width: 80
            asynchronous: true
            visible: false
        }
        FastBlur { anchors.fill: blurArt; source: blurArt; radius: 64; opacity: 0.9 }
    }
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.rgba(0, 0, 0, 0.30) }
            GradientStop { position: 0.5; color: Qt.rgba(0, 0, 0, 0.55) }
            GradientStop { position: 1; color: Qt.rgba(0, 0, 0, 0.82) }
        }
    }

    // The cover's colours: its pixels, shrunk to 32 × 32 here, picked by the core.
    Canvas {
        id: sampler
        x: -64
        width: 32
        height: 32
        opacity: 0
        onImageLoaded: if (np.song && Theme.image(np.song) && isImageLoaded(Theme.image(np.song))) sample(Theme.image(np.song))
        function sample(url) {
            var c = getContext("2d")
            c.clearRect(0, 0, 32, 32)
            c.drawImage(url, 0, 0, 32, 32)
            var d = c.getImageData(0, 0, 32, 32).data
            var px = []
            for (var i = 0; i + 3 < d.length; i += 4) px.push(((d[i + 3] * 16777216) + (d[i] << 16) + (d[i + 1] << 8) + d[i + 2]))
            core.call("music.palette", { pixels: px }, function(ok, r) {
                if (!ok || !np.song || Theme.image(np.song) !== url) return
                if (r.colors) np.colors = r.colors.map(function(h) { return Qt.darker(h, 1.0) })
                np.songColors = r.song ? r.song.map(function(h) { return Qt.darker(h, 1.0) }) : []
            })
        }
    }

    // The top: close, where it's playing from, and the menu.
    GlassIcon { id: closeButton; x: 20; y: 14; size: 42; iconSize: 28; icon: "down"; tip: "Close"; onClicked: win.back() }
    Column {
        anchors { horizontalCenter: parent.horizontalCenter; verticalCenter: closeButton.verticalCenter }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: {
                if (np.live) return "INTERNET RADIO  •  LIVE"
                // With the DJ on, the set it's playing (as Sonicwave's tag: "DJ • ON REPEAT").
                if (np.m.dj && np.m.djSet) return "DJ  •  " + String(np.m.djSet).toUpperCase()
                for (var i = 0; i < win.accounts.length; i++) if (win.accounts[i].id === np.account && win.accounts[i].server) return String(win.accounts[i].server.kindName || win.accounts[i].server.kind || "Server").toUpperCase() + "  •  STREAMING"
                return "SERVER  •  STREAMING"
            }
            color: Theme.alpha("white", 0.62)
            font.pixelSize: Theme.labelMedium
            font.weight: Font.Medium
            font.letterSpacing: 2
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: !!np.m.format
            text: String(np.m.format || "").toUpperCase()
            color: Theme.alpha("white", 0.3)
            font.pixelSize: Theme.labelSmall
            font.letterSpacing: 1.5
        }
    }
    GlassIcon {
        anchors { right: moreButton.left; rightMargin: 10; verticalCenter: closeButton.verticalCenter }
        size: 42; iconSize: 21; icon: "devices"; tip: "Devices"
        iconColor: win.otherDevices.some(function(d) { return d.playing }) ? Theme.connect : "white"
        onClicked: win.openDevices()
    }
    GlassIcon {
        id: moreButton
        anchors { right: parent.right; rightMargin: 20; verticalCenter: closeButton.verticalCenter }
        size: 42
        iconSize: 22
        icon: "more"
        tip: "More"
        onClicked: {
            if (!np.song) return
            var e = []
            if (np.song.albumId) e.push({ text: "Go to album", icon: "album", action: function() { win.openAlbum(np.song.albumId) } })
            if (np.artistId()) e.push({ text: "Go to artist", icon: "person", action: function() { win.openArtist(np.artistId()) } })
            e.push({ text: "Song radio", icon: "radio", action: function() { win.openRadio(np.song, "music.radio") } })
            e.push({ text: "Instant mix", icon: "sparkle", action: function() { win.openRadio(np.song, "music.instantMix") } })
            e.push({ text: "Send to DJ Deck", icon: "djdeck", action: function() { win.sendToDeck(np.song) } })
            e.push({ text: "Sound settings", icon: "equalizer", action: function() { win.open("settings", { which: "music" }) } })
            win.showMenu(moreButton, moreButton.width, moreButton.height + 8, e, true)
        }
    }

    Text {
        anchors.centerIn: parent
        visible: !np.song
        text: "Nothing is playing."
        color: Theme.alpha("white", 0.62)
        font.pixelSize: Theme.bodyLarge
    }

    // The record (or the lyrics), with Sing and the DJ either side.
    Item {
        id: stage
        visible: !!np.song
        x: np.wide ? Math.max(24, (np.width - panel.width - width - 64) / 2) : (np.width - width) / 2
        y: np.wide ? closeButton.y + closeButton.height + 12 + (np.height - closeButton.height - 40 - height) / 2 : closeButton.y + closeButton.height + 8
        width: np.wide ? Math.min(np.height - 120, np.width - panel.width - 120, 620) : Math.min(np.width - 48, 560)
        height: np.wide ? width : Math.max(160, np.height - panel.height - closeButton.height - 40)
        CoverView {
            anchors.fill: parent
            visible: !np.showLyrics || np.lyrics.length === 0
            url: Theme.image(np.song)
            playing: !!np.m.playing
            disc: np.disc
            pulse: np.pulse
            speed: np.m.speed || 1
            tones: np.tones
            levels: np.levels
            bass: np.bass
            frame: np.vizFrame
            onToggle: win.setMusicSetting("discArt", !np.disc)
            onTogglePulse: np.togglePulse()
        }
        LyricsView {
            anchors.fill: parent
            visible: np.showLyrics && np.lyrics.length > 0
            lines: np.lyrics
            timed: np.timed
            current: np.currentLine
            accent: np.main
            source: np.lyricsSource
            title: np.song ? np.song.name || "" : ""
            artist: Theme.artistOf(np.song)
            cover: Theme.image(np.song)
            tones: np.tones
            onSeek: function(ms) { np.seek(ms) }
            onShared: function(message) { win.say(message) }
        }
        SideButton {
            visible: !np.showLyrics
            anchors { left: parent.left; bottom: parent.bottom }
            icon: "mic"
            label: "Sing"
            on: np.m.vocals !== undefined && np.m.vocals < 0.999
            color: np.main
            dimmed: np.lyrics.length === 0 && !on
            onClicked: {
                if (!on && np.lyrics.length === 0) { win.say("This song is not available for Sing mode because it has no lyrics available."); return }
                core.call("music.sing", { on: !on }, win.musicDone)
                if (!on) np.showLyrics = true
            }
        }
        // With the DJ on: Switch It Up (a different kind of set right away); hold or right-click to stop the DJ.
        SideButton {
            visible: !np.showLyrics
            anchors { right: parent.right; bottom: parent.bottom }
            icon: "sonic"
            label: !on ? "Start DJ" : np.switching ? "Switching…" : "Switch It Up"
            on: !!np.m.dj
            holdable: on
            color: np.main
            onClicked: on ? np.switchUp() : core.call("music.dj", { accountId: np.account, on: true }, win.musicDone)
            onHeld: core.call("music.dj", { accountId: np.account, on: false }, win.musicDone)
        }
    }

    // The song, and everything to do with it.
    Column {
        id: panel
        visible: !!np.song
        width: np.wide ? Math.min(500, np.width * 0.42) : Math.min(np.width - 48, 560)
        x: np.wide ? stage.x + stage.width + 64 : (np.width - width) / 2
        y: np.wide ? Math.max(closeButton.y + closeButton.height + 12, (np.height - height) / 2 + 20) : np.height - height - 16
        spacing: 0
        // The line being sung (click for all of them).
        Item {
            width: parent.width
            height: 44
            visible: np.lyrics.length > 0 && !np.showLyrics
            Text {
                anchors.centerIn: parent
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: {
                    var at = np.currentLine >= 0 && np.currentLine < np.lyrics.length ? np.lyrics[np.currentLine] : null
                    var line = at ? at.text : (np.lyrics.filter(function(l) { return l.text })[0] || { text: "" }).text
                    return line ? "♪  " + line : "♪"
                }
                color: Theme.alpha("white", 0.62)
                font.pixelSize: Theme.titleMedium
                elide: Text.ElideRight
            }
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: np.showLyrics = true }
        }
        // The song, in its colours.
        Item {
            width: parent.width
            height: title.implicitHeight + 4
            Text {
                id: title
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: np.song ? np.song.name || "" : ""
                font.pixelSize: 26
                font.weight: Font.Bold
                elide: Text.ElideRight
                color: "white"
                visible: false
            }
            LinearGradient {
                anchors.fill: title
                source: title
                start: Qt.point(0, 0)
                end: Qt.point(title.width, title.height)
                gradient: Gradient {
                    GradientStop { position: 0; color: Qt.lighter(np.main, 1.25) }
                    GradientStop { position: 1; color: Qt.lighter(np.second, 1.25) }
                }
            }
        }
        LinkText {
            width: parent.width
            text: Theme.artistOf(np.song)
            color: "white"
            size: Theme.titleMedium
            link: np.artistId() !== ""
            onClicked: win.openArtist(np.artistId())
        }
        LinkText {
            width: parent.width
            visible: !!(np.song && np.song.album)
            text: np.song ? np.song.album || "" : ""
            color: Theme.alpha("white", 0.62)
            size: Theme.titleMedium
            link: !!(np.song && np.song.albumId)
            onClicked: win.openAlbum(np.song.albumId)
        }
        // Less of this, block · copy, add to a playlist, like.
        Item {
            width: parent.width
            height: 58
            Row {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                GlassIcon { icon: "thumbDown"; tip: "Less like this"; onClicked: { win.blockSong(np.song, false); win.nextSong() } }
                GlassIcon { icon: "block"; tip: "Block the artist"; onClicked: blockAsk.open() }
            }
            Row {
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                spacing: 10
                GlassIcon { icon: "addCircle"; tip: "Add to a playlist"; onClicked: playlistPicker.pick([np.song.id]) }
                GlassIcon {
                    icon: np.liked ? "favorite" : "favoriteBorder"
                    on: np.liked
                    tip: np.liked ? "Liked" : "Like"
                    onClicked: {
                        var want = !np.liked
                        np.liked = want
                        core.call("music.setFavorite", { accountId: np.account, id: np.song.id, favorite: want }, function(ok, r) { if (!ok) { np.liked = !want; win.say(r.message) } })
                    }
                }
            }
        }
        // Where in the song: the waveform, else the glass slider; live radio has neither.
        Item {
            width: parent.width
            height: np.live ? 40 : (np.bars && np.bars.length ? 60 : 34)
            Text {
                visible: np.live
                anchors.centerIn: parent
                text: "LIVE  ·  " + Theme.time(np.position)
                color: np.main
                font.pixelSize: Theme.labelLarge
                font.weight: Font.DemiBold
            }
            Waveform {
                anchors.fill: parent
                anchors.topMargin: 6
                visible: !np.live && !!np.bars && np.bars.length > 0
                bars: np.bars || []
                fraction: np.m.durationMs > 0 ? Math.min(1, np.shown / np.m.durationMs) : 0
                playedFrac: np.seeking && np.m.durationMs > 0 ? Math.min(1, np.position / np.m.durationMs) : -1
                moving: !!np.m.playing
                from: np.blending ? np.prevBars : null
                morph: np.blending ? (np.blend.progress || 0) : 1
                tones: np.tones
                levels: np.levels
                bass: np.bass
                frame: np.vizFrame
                onDrag: function(f) { np.seeking = true; np.seekTo = f * (np.m.durationMs || 0) }
                onDropped: function(f) { np.seeking = false; np.seek(f * (np.m.durationMs || 0)) }
            }
            GlassSlider {
                anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter }
                visible: !np.live && !(np.bars && np.bars.length)
                from: 0
                to: Math.max(1, np.m.durationMs || 1)
                value: np.position
                accent: np.main
                onMoved: function(v) { np.seeking = true; np.seekTo = v }
                onReleased: function(v) { np.seeking = false; np.seek(v) }
            }
        }
        Item {
            visible: !np.live
            width: parent.width
            height: 22
            Text { text: Theme.time(np.shown); color: np.seeking ? np.tones[0] : Theme.alpha("white", 0.62); font.pixelSize: Theme.labelLarge; font.weight: np.seeking ? Font.Bold : Font.Medium }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: np.blending && (np.blend.progress || 0) < 1
                text: np.blendLabel(np.blend)
                color: Theme.alpha(np.tones[0], Math.max(0.3, Math.min(1, 1 - Math.pow(np.blending ? (np.blend.progress || 0) : 1, 2))))
                font.pixelSize: Theme.labelMedium
                font.weight: Font.DemiBold
            }
            Text { anchors.right: parent.right; text: "-" + Theme.time((np.m.durationMs || 0) - np.shown); color: Theme.alpha("white", 0.62); font.pixelSize: Theme.labelLarge; font.weight: Font.Medium }
        }
        // The controls.
        Item {
            width: parent.width
            height: 100
            Item {
                anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                width: 48
                height: 48
                // On: a lens of bright glass behind it.
                Rectangle { anchors.fill: parent; radius: 24; visible: !!np.m.shuffle; color: Qt.rgba(1, 1, 1, 0.20) }
                Edge { anchors.fill: parent; radius: 24; strength: 1.2; visible: !!np.m.shuffle }
                IconButton {
                    anchors.fill: parent
                    size: 48
                    iconSize: 28
                    icon: "shuffle"
                    color: np.m.shuffle ? "white" : Theme.alpha("white", 0.62)
                    onClicked: core.call("music.setShuffle", { on: !np.m.shuffle }, win.musicDone)
                }
            }
            IconButton {
                x: parent.width * 0.27 - width / 2
                anchors.verticalCenter: parent.verticalCenter
                size: 60
                iconSize: 44
                icon: "previous"
                onClicked: win.previousSong()
            }
            // The glass play button with Sonicwave's waves round it, swelling a little with the bass. Hold it (or
            // right-click) to turn the visualizer off or on.
            PlayRing {
                anchors.centerIn: parent
                width: 120
                height: 120
                visible: np.pulse && !!np.m.playing
                button: 80
                tones: np.tones
                levels: np.levels
                bass: np.bass
                frame: np.vizFrame
            }
            Item {
                anchors.centerIn: parent
                width: 80
                height: 80
                scale: 1 + 0.05 * (np.pulse && np.m.playing ? np.bass : 0)
                Item {
                    id: playButton
                    anchors.fill: parent
                    RectangularGlow { anchors.fill: parent; glowRadius: 14; spread: 0; color: Qt.rgba(0, 0, 0, 0.45); cornerRadius: 40 + glowRadius }
                    Rectangle { anchors.fill: parent; radius: 40; color: Qt.rgba(1, 1, 1, playPress.containsMouse ? 0.22 : 0.16) }
                    Edge { anchors.fill: parent; radius: 40; strength: 1.3 }
                    Icon { anchors.centerIn: parent; visible: !np.m.buffering; name: np.m.playing ? "pause" : "play"; size: 42; color: "white" }
                    Spinner { anchors.centerIn: parent; visible: !!np.m.buffering; size: 30; color: "white" }
                    Press {
                        id: playPress
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        pressAndHoldInterval: 500
                        property bool wasHeld: false
                        onPressed: wasHeld = false
                        onPressAndHold: { wasHeld = true; np.togglePulse() }
                        onClicked: function(m) {
                            if (m && m.button === Qt.RightButton) np.togglePulse()
                            else if (!wasHeld) win.toggleMusic()
                        }
                    }
                }
            }
            IconButton {
                x: parent.width * 0.73 - width / 2
                anchors.verticalCenter: parent.verticalCenter
                size: 60
                iconSize: 44
                icon: "next"
                enabled: !!np.m.hasNext
                onClicked: win.nextSong()
            }
            // Repeat; hold it (or right-click) for radio: what plays when the queue runs out.
            Item {
                id: repeatButton
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                width: 64
                height: 58
                readonly property bool lit: np.repeatMode !== "off" || np.radioOn
                Rectangle { anchors.fill: parent; radius: height / 2; color: Qt.rgba(1, 1, 1, repeatButton.lit ? (repeatArea.containsMouse ? 0.25 : 0.20) : repeatArea.containsMouse ? 0.08 : 0) }
                Edge { anchors.fill: parent; radius: height / 2; strength: 1.2; visible: repeatButton.lit }
                Column {
                    anchors.centerIn: parent
                    spacing: 2
                    Icon {
                        anchors.horizontalCenter: parent.horizontalCenter
                        name: np.repeatMode === "one" ? "repeatOne" : np.radioOn ? Theme.radioIcon(np.radioMode) : "repeat"
                        size: 28
                        color: repeatButton.lit ? "white" : Theme.alpha("white", 0.62)
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: np.repeatMode === "one" ? "repeat 1" : np.repeatMode === "all" ? "repeat" : np.radioOn ? (Theme.radioModes.filter(function(r) { return r[0] === np.radioMode })[0] || ["", "radio"])[1] : "hold"
                        color: repeatButton.lit ? "white" : Theme.alpha("white", 0.62)
                        font.pixelSize: Theme.labelSmall
                        font.weight: repeatButton.lit ? Font.DemiBold : Font.Normal
                    }
                }
                MouseArea {
                    id: repeatArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    pressAndHoldInterval: 450
                    property bool held: false
                    onPressed: held = false
                    onPressAndHold: { held = true; np.radioMenu(repeatButton, repeatButton.width, 0) }
                    onClicked: function(m) {
                        if (m.button === Qt.RightButton) np.radioMenu(repeatButton, repeatButton.width, 0)
                        else if (!held) np.cycleRepeat()
                    }
                }
            }
        }
        // The tools.
        Item {
            width: parent.width
            height: 66
            Rectangle { anchors.fill: parent; radius: height / 2; color: Qt.rgba(1, 1, 1, 0.05) }
            Edge { anchors.fill: parent; radius: height / 2; strength: 1 }
            Row {
                anchors.centerIn: parent
                spacing: Math.max(0, (parent.width - 16 - 6 * 66) / 5)
                NowTool { icon: "quote"; label: "Lyrics"; on: np.showLyrics; color: np.main; enabled: np.lyrics.length > 0; onClicked: np.showLyrics = !np.showLyrics }
                NowTool { icon: "equalizer"; label: "Sound"; on: !!(win.musicSettings.sound && win.musicSettings.sound.eq && win.musicSettings.sound.eq.on); color: np.main; onClicked: win.open("settings", { which: "music" }) }
                NowTool {
                    icon: "timer"
                    label: !np.m.sleep ? "Sleep" : np.m.sleep.endOfSong ? "End" : np.m.sleep.leftMs >= 60000 ? Math.ceil(np.m.sleep.leftMs / 60000) + " min" : Theme.time(np.m.sleep.leftMs)
                    on: !!np.m.sleep
                    color: np.main
                    onClicked: sleepDialog.open()
                }
                NowTool {
                    icon: "speed"
                    label: Math.abs((np.m.speed || 1) - 1) > 0.001 ? Number(np.m.speed).toFixed(2).replace(/\.?0+$/, "") + "×" : "Speed"
                    on: Math.abs((np.m.speed || 1) - 1) > 0.001 || Math.abs((np.m.pitch || 1) - 1) > 0.001
                    color: np.main
                    onClicked: speedDialog.open()
                }
                // Automix on or off (with a word about it); hold or right-click for its options, as Sonicwave has it.
                NowTool {
                    icon: "infinite"
                    label: "Automix"
                    on: !!win.musicSettings.automix
                    color: np.main
                    holdable: true
                    onClicked: {
                        var want = !win.musicSettings.automix
                        win.setMusicSetting("automix", want)
                        win.say(want ? "Automix on (hold the button, or right-click it, for styles and options)" : "Automix off")
                    }
                    onHeld: automixSheet.open()
                }
                NowTool { icon: "queue"; label: "Queue"; color: np.main; onClicked: win.open("queue", {}) }
            }
        }
        // How loud.
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            topPadding: 14
            spacing: 10
            Icon { name: "volume"; size: 18; color: Theme.alpha("white", 0.62); anchors.verticalCenter: parent.verticalCenter }
            GlassSlider {
                width: Math.min(260, panel.width - 80)
                anchors.verticalCenter: parent.verticalCenter
                from: 0
                to: 1
                value: np.m.volume !== undefined ? np.m.volume : 1
                accent: "white"
                wheelChanges: true
                onMoved: function(v) { core.call("music.settings.set", { volume: v }, function() {}) }
                onReleased: function(v) { core.call("music.settings.set", { volume: v }, function(ok, r) { if (ok) win.musicSettings = r }) }
            }
        }
        Text {
            visible: !!np.m.singStatus && np.m.vocals !== undefined && np.m.vocals < 0.999
            width: parent.width
            topPadding: 6
            horizontalAlignment: Text.AlignHCenter
            text: np.m.singStatus || ""
            color: np.main
            font.pixelSize: Theme.labelSmall
            elide: Text.ElideRight
        }
    }

    GlassDialog {
        id: blockAsk
        readonly property string artist: Theme.artistOf(np.song).split(", ")[0]
        title: "Block " + artist + "?"
        text: "Their songs won't play in your mixes, song radio or the DJ's sets. You can undo it in your taste profile, on the Stats page."
        buttons: [
            PillButton { text: "Block"; onClicked: { blockAsk.close(); win.blockSong(np.song, true); win.nextSong() } },
            PillButton { kind: "text"; text: "Cancel"; onClicked: blockAsk.close() }
        ]
    }
    SleepDialog { id: sleepDialog; accent: np.main }
    AutomixDialog { id: automixSheet }
    SpeedDialog { id: speedDialog; accent: np.main }
}
