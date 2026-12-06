import QtQuick
import QtQuick.Controls

// A tab's own settings, opened from the gear on its header: "Media Settings" (how films and shows play) or "Music
// Settings" (playing and sound, the DJ's voice, the library copy). The title stays exactly where the tab's title
// was and Back is exactly where the gear was.
Item {
    id: pg
    property string which: "media"
    readonly property var s: win.musicSettings || ({})
    readonly property var v: win.videoSettings || ({})
    readonly property var sound: s.sound || ({})
    readonly property var eq: sound.eq || ({})
    readonly property real column: Math.min(820, width - 40)
    readonly property var languages: [["eng", "English"], ["spa", "Spanish"], ["fre", "French"], ["ger", "German"], ["ita", "Italian"],
        ["por", "Portuguese"], ["dut", "Dutch"], ["swe", "Swedish"], ["nor", "Norwegian"], ["dan", "Danish"], ["fin", "Finnish"],
        ["pol", "Polish"], ["rus", "Russian"], ["jpn", "Japanese"], ["kor", "Korean"], ["chi", "Chinese"], ["hin", "Hindi"],
        ["ara", "Arabic"], ["tur", "Turkish"], ["gre", "Greek"]]
    readonly property var bitrates: [[0, "No limit"], [120000000, "120 Mbps"], [80000000, "80 Mbps"], [40000000, "40 Mbps"],
        [20000000, "20 Mbps"], [10000000, "10 Mbps"], [8000000, "8 Mbps"], [4000000, "4 Mbps"], [2000000, "2 Mbps"], [1000000, "1 Mbps"]]
    readonly property var qualities: [[0, "Original file"], [320, "320 kbit/s"], [256, "256 kbit/s"], [192, "192 kbit/s"], [128, "128 kbit/s"], [96, "96 kbit/s"]]
    property var voices: null
    property string voiceStatus: ""
    property var ahead: []          // samples still to fetch ahead: [voice, mood] pairs
    property bool fetching: false
    property var presets: []
    // Automix's rows as the core words them (music.automix), asked again whenever the settings change.
    property var automixRows: []
    function loadAutomix() { core.call("music.automix", {}, function(ok, r) { if (ok) pg.automixRows = r.rows || [] }) }
    Connections {
        target: win
        function onMusicSettingsChanged() { if (pg.which === "music") pg.loadAutomix() }
    }
    function djMood() { return pg.s.djMood || "normal" }
    function voiceName(id) {
        var list = pg.voices || []
        for (var i = 0; i < list.length; i++) if (list[i].id === id) return list[i].name
        return "your DJ"
    }
    // A PC voice's sample in a mood, played by the core. Sidecar makes every one ahead and the core keeps each it
    // fetched, so it plays at once; the note only shows when one takes a while. The built-in voice has no sound here.
    function sample(id, mood) {
        if (!id) return
        slowSample.restart()
        core.call("music.dj.sample", { accountId: win.musicAccount, voice: id, name: pg.voiceName(id), mood: mood }, function(ok, r) {
            slowSample.stop()
            if (ok && r.wav) {
                pg.voiceStatus = ""
                core.call("music.dj.play", { wav: r.wav, duck: false })
            } else {
                pg.voiceStatus = "Couldn't make the sample: " + (r.message || "")
            }
            pg.fetchAhead(mood, id)
        })
    }
    Timer { id: slowSample; interval: 1500; onTriggered: pg.voiceStatus = "Making a sample on your PC…" }
    // Samples fetched ahead, one at a time: the mood showing for every voice, then every mood of the chosen voice.
    function fetchAhead(mood, chosen) {
        var list = pg.voices || [], wanted = []
        var moods = ["normal", "hype", "chill", "sassy", "angry", "sad", "funny"]
        for (var i = 0; i < list.length; i++) if (list[i].id === chosen) wanted.push([chosen, mood])
        for (i = 0; i < list.length; i++) if (list[i].id !== chosen) wanted.push([list[i].id, mood])
        if (chosen) for (i = 0; i < moods.length; i++) if (moods[i] !== mood) wanted.push([chosen, moods[i]])
        pg.ahead = wanted
        if (!pg.fetching) pg.nextAhead()
    }
    function nextAhead() {
        if (pg.ahead.length === 0) { pg.fetching = false; return }
        pg.fetching = true
        var item = pg.ahead[0]
        pg.ahead = pg.ahead.slice(1)
        core.call("music.dj.sample", { accountId: win.musicAccount, voice: item[0], name: pg.voiceName(item[0]), mood: item[1] }, function(ok) {
            if (ok) pg.nextAhead()
            else { pg.ahead = []; pg.fetching = false }  // the PC isn't answering: no point asking for the rest
        })
    }
    function setSound(key, value) {
        var copy = JSON.parse(JSON.stringify(sound))
        copy[key] = value
        win.setMusicSetting("sound", copy)
    }
    function setEq(key, value) {
        var copy = JSON.parse(JSON.stringify(eq))
        copy[key] = value
        setSound("eq", copy)
    }
    function db(x) { return x > 0.05 ? "+" + x.toFixed(1) + " dB" : x < -0.05 ? x.toFixed(1) + " dB" : "0 dB" }
    Component.onCompleted: {
        if (which !== "music" || !win.musicAccount) return
        win.loadMusicStatus()
        loadAutomix()
        // The PC loads its voice now; last time's list shows at once and the PC's answer replaces it.
        core.call("music.dj.warm", { accountId: win.musicAccount })
        var kept = core.callNow("music.dj.voices", { accountId: win.musicAccount, cached: true })
        if (kept && kept.voices && kept.voices.length) pg.voices = kept.voices
        else voiceStatus = "Checking your PC…"
        core.call("music.dj.voices", { accountId: win.musicAccount }, function(ok, r) {
            if (ok) {
                pg.voices = r.voices || []
                pg.voiceStatus = ""
            } else {
                if (!pg.voices || !pg.voices.length) pg.voices = []
                pg.voiceStatus = r.message || ""
            }
            pg.fetchAhead(pg.djMood(), pg.s.djVoice || "")
        })
        core.call("music.eq.presets", {}, function(ok, r) { if (ok) pg.presets = r.presets || [] })
    }

    Header {
        id: header
        width: parent.width
        settingsMode: true
        title: pg.which === "music" ? "Music" : "Media"
        subtitle: "Settings"
        onBack: win.back()
    }
    Flickable {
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

            // ---------------------------------------------------- films and shows
            SectionTitle { visible: pg.which === "media"; text: "Playback" }
            SettingsCard {
                visible: pg.which === "media"
                SettingChoice { title: "Streaming quality"; detail: "The most a film may use; above this the server converts it"; value: pg.v.maxBitrate || 0; options: pg.bitrates; onPicked: function(x) { win.setVideoSetting("maxBitrate", x) } }
                SettingChoice { title: "Audio language"; value: pg.v.audioLanguage || ""; options: [["", "The file's default"]].concat(pg.languages); onPicked: function(x) { win.setVideoSetting("audioLanguage", x) } }
                SettingChoice {
                    title: "Subtitles"
                    value: pg.v.subtitleMode || "default"
                    options: [["default", "As the server suggests"], ["always", "Always"], ["forced", "Only signs and foreign lines"], ["off", "Off"]]
                    onPicked: function(x) { win.setVideoSetting("subtitleMode", x) }
                }
                SettingChoice {
                    visible: pg.v.subtitleMode === "always"
                    title: "Subtitle language"
                    value: pg.v.subtitleLanguage || ""
                    options: [["", "The audio's language"]].concat(pg.languages)
                    onPicked: function(x) { win.setVideoSetting("subtitleLanguage", x) }
                }
                SettingSlider { title: "Subtitle size"; from: 0.5; to: 3; stepSize: 0.1; value: pg.v.subtitleScale || 1; label: function(x) { return x.toFixed(1) + "×" }; onDone: function(x) { win.setVideoSetting("subtitleScale", x) } }
                SettingChoice {
                    title: "Intros and recaps"
                    value: pg.v.skipIntro || "ask"
                    options: [["ask", "Show a Skip button"], ["auto", "Skip them"], ["off", "Play them"]]
                    onPicked: function(x) { win.setVideoSetting("skipIntro", x) }
                }
                SettingSwitch { title: "Play the next episode"; detail: "Counts down at the end of an episode"; checked: pg.v.autoplayNext !== false; onToggled: function(on) { win.setVideoSetting("autoplayNext", on) } }
                SettingSwitch { title: "Hardware decoding"; detail: "Turn off if a video shows wrong colours or blocks"; checked: pg.v.hardwareDecoding !== false; divider: false; onToggled: function(on) { win.setVideoSetting("hardwareDecoding", on) } }
            }

            // ---------------------------------------------------- music
            Text { visible: pg.which === "music" && !win.musicAccount; text: "There's no music library on your servers."; color: Theme.dim; font.pixelSize: Theme.bodyLarge }
            SectionTitle { visible: pg.which === "music" && !!win.musicAccount; text: "Playback and sound" }
            SettingsCard {
                visible: pg.which === "music" && !!win.musicAccount
                SettingSlider { title: "Crossfade"; from: 0; to: 12; stepSize: 1; value: pg.s.crossfadeSec || 0; label: function(x) { return Math.round(x) === 0 ? "Gapless" : Math.round(x) + " s" }; onDone: function(x) { win.setMusicSetting("crossfadeSec", Math.round(x)) } }
                // Automix, as the phone has it: the rows, their words and choices come from the core.
                Repeater {
                    model: pg.automixRows
                    Column {
                        id: ar
                        required property var modelData
                        readonly property var now: pg.s[modelData.setting] !== undefined ? pg.s[modelData.setting] : modelData.value
                        width: parent ? parent.width : 500
                        SettingSwitch {
                            visible: ar.modelData.kind === "switch"
                            title: ar.modelData.title
                            detail: ar.modelData.detail || ""
                            checked: !!ar.now
                            onToggled: function(on) { win.setMusicSetting(ar.modelData.setting, on) }
                        }
                        SettingChoice {
                            visible: ar.modelData.kind === "choice"
                            title: ar.modelData.title
                            value: ar.now
                            divider: !ar.modelData.note
                            options: (ar.modelData.options || []).map(function(o) { return [o.value, o.title] })
                            onPicked: function(x) { win.setMusicSetting(ar.modelData.setting, x) }
                        }
                        Text {
                            visible: !!ar.modelData.note
                            width: parent.width
                            text: ar.modelData.note || ""
                            color: Theme.dim
                            font.pixelSize: Theme.bodySmall
                            wrapMode: Text.WordWrap
                            bottomPadding: 10
                        }
                        Rectangle { visible: !!ar.modelData.note; width: parent.width; height: 1; color: Theme.alpha(Theme.dim, 0.12) }
                    }
                }
                SettingSwitch { title: "Volume leveling"; detail: "Plays every song at the same loudness"; checked: (pg.s.leveling || "track") !== "off"; divider: false; onToggled: function(on) { win.setMusicSetting("leveling", on ? "track" : "off") } }
            }
            // The DJ's voice and mood.
            SettingsCard {
                visible: pg.which === "music" && !!win.musicAccount
                title: "DJ voice"
                detail: "The built-in voice, or a natural one made on your PC. Click a PC voice or a mood to hear it."
                Repeater {
                    model: [{ id: "", name: "The built-in voice" }].concat(pg.voices || [])
                    Item {
                        width: parent ? parent.width : 400
                        height: 44
                        readonly property bool chosen: (pg.s.djVoice || "") === modelData.id
                        Rectangle { anchors { fill: parent; leftMargin: -8; rightMargin: -8 } radius: 12; color: Qt.rgba(1, 1, 1, vp.containsMouse ? 0.05 : 0) }
                        Rectangle {
                            id: dot
                            width: 20
                            height: 20
                            radius: 10
                            anchors.verticalCenter: parent.verticalCenter
                            color: "transparent"
                            border.width: 2
                            border.color: parent.chosen ? Theme.accent : Theme.dim
                            Rectangle { anchors.centerIn: parent; width: 10; height: 10; radius: 5; color: Theme.accent; visible: parent.parent.chosen }
                        }
                        Text { anchors { left: dot.right; leftMargin: 12; verticalCenter: parent.verticalCenter } text: modelData.name || ""; color: Theme.text; font.pixelSize: Theme.bodyLarge }
                        Press {
                            id: vp
                            target: null
                            onClicked: {
                                win.setMusicSetting("djVoice", modelData.id)
                                pg.sample(modelData.id, pg.djMood())
                            }
                        }
                    }
                }
                Text { visible: pg.voiceStatus !== ""; width: parent ? parent.width : 400; text: pg.voiceStatus; color: Theme.dim; font.pixelSize: Theme.bodySmall; wrapMode: Text.WordWrap; bottomPadding: 6 }
                Text { topPadding: 8; bottomPadding: 8; text: "DJ mood"; color: Theme.text; font.pixelSize: Theme.titleSmall; font.weight: Font.DemiBold }
                Flow {
                    width: parent ? parent.width : 400
                    spacing: 8
                    bottomPadding: 10
                    Repeater {
                        model: [["normal", "Normal"], ["hype", "Hype"], ["chill", "Chill"], ["sassy", "Sassy"], ["angry", "Angry"], ["sad", "Sad"], ["funny", "Funny"]]
                        Chip {
                            small: true
                            label: modelData[1]
                            selected: (pg.s.djMood || "normal") === modelData[0]
                            onClicked: {
                                win.setMusicSetting("djMood", modelData[0])
                                pg.sample(pg.s.djVoice || "", modelData[0])
                            }
                        }
                    }
                }
            }
            SettingsCard {
                visible: pg.which === "music" && !!win.musicAccount
                SettingChoice { title: "Stream quality"; value: pg.s.streamKbps || 0; options: pg.qualities; onPicked: function(x) { win.setMusicSetting("streamKbps", x) } }
                SettingSwitch { title: "Skip silence"; detail: "Leaves out long quiet stretches, such as a song's silent ending"; checked: !!pg.s.skipSilence; onToggled: function(on) { win.setMusicSetting("skipSilence", on) } }
                SettingSwitch { title: "Lyrics from LRCLIB"; detail: "When your server has none for a song"; checked: pg.s.onlineLyrics !== false; divider: false; onToggled: function(on) { win.setMusicSetting("onlineLyrics", on) } }
            }
            // Now playing.
            SettingsCard {
                visible: pg.which === "music" && !!win.musicAccount
                SettingSwitch { title: "Keep the screen on"; detail: "While Now playing shows and music plays, the screen doesn't sleep or lock by itself"; checked: pg.s.keepScreenOn !== false; onToggled: function(on) { win.setMusicSetting("keepScreenOn", on) } }
                SettingSwitch { title: "Visualizer"; detail: "Bars round the cover and waves round the play button, moving with the music (or hold the cover)"; checked: pg.s.vizPulse !== false; onToggled: function(on) { win.setMusicSetting("vizPulse", on) } }
                SettingSwitch { title: "Spinning record"; detail: "The song as a record that turns while it plays (or click the cover)"; checked: pg.s.discArt !== false; divider: false; onToggled: function(on) { win.setMusicSetting("discArt", on) } }
            }
            // The equalizer.
            SettingsCard {
                visible: pg.which === "music" && !!win.musicAccount
                SettingSwitch { title: "Equalizer"; checked: !!pg.eq.on; divider: !!pg.eq.on; onToggled: function(on) { pg.setEq("on", on) } }
                Flow {
                    visible: !!pg.eq.on
                    width: parent ? parent.width : 400
                    topPadding: 8
                    spacing: 8
                    Chip {
                        id: presetChip
                        small: true
                        label: "Presets  ⌄"
                        onClicked: win.showMenu(presetChip, 0, presetChip.height + 6, pg.presets.map(function(p) {
                            return { text: p.name, action: function() {
                                core.call("music.eq.preset", { name: p.name, bands: (pg.eq.bands || []).length || 10 }, function(ok, r) { if (ok) pg.setEq("bands", r.bands) })
                            } }
                        }), false)
                    }
                    Chip {
                        small: true
                        label: "Flat"
                        onClicked: {
                            var copy = JSON.parse(JSON.stringify(pg.eq))
                            copy.preamp = 0; copy.bass = 0; copy.treble = 0
                            copy.bands = (pg.eq.bands || new Array(10)).map(function() { return 0 })
                            pg.setSound("eq", copy)
                        }
                    }
                }
                SettingSlider { visible: !!pg.eq.on; title: "Preamp"; from: -12; to: 12; stepSize: 0.5; value: pg.eq.preamp || 0; label: pg.db; onDone: function(x) { pg.setEq("preamp", x) } }
                SettingSlider { visible: !!pg.eq.on; title: "Bass"; from: -12; to: 12; stepSize: 0.5; value: pg.eq.bass || 0; label: pg.db; onDone: function(x) { pg.setEq("bass", x) } }
                SettingSlider { visible: !!pg.eq.on; title: "Treble"; from: -12; to: 12; stepSize: 0.5; value: pg.eq.treble || 0; label: pg.db; onDone: function(x) { pg.setEq("treble", x) } }
                Repeater {
                    model: pg.eq.on ? (pg.eq.bands || []) : []
                    SettingSlider {
                        readonly property var names: ["31 Hz", "62 Hz", "125 Hz", "250 Hz", "500 Hz", "1 kHz", "2 kHz", "4 kHz", "8 kHz", "16 kHz"]
                        title: (pg.eq.bands || []).length === 10 ? names[index] : "Band " + (index + 1)
                        from: -12
                        to: 12
                        stepSize: 0.5
                        value: modelData
                        label: pg.db
                        onDone: function(x) { var b = (pg.eq.bands || []).slice(); b[index] = x; pg.setEq("bands", b) }
                    }
                }
                SettingSwitch { visible: !!pg.eq.on; title: "Prevent clipping"; detail: "Turns the music down as far as the boosts need"; checked: pg.sound.preventClipping !== false; divider: false; onToggled: function(on) { pg.setSound("preventClipping", on) } }
            }
            SettingsCard {
                visible: pg.which === "music" && !!win.musicAccount
                SettingSlider {
                    title: "Balance"
                    from: -1
                    to: 1
                    stepSize: 0.1
                    value: pg.sound.balance || 0
                    label: function(x) { return x < -0.01 ? "L " + Math.round(-x * 100) + "%" : x > 0.01 ? "R " + Math.round(x * 100) + "%" : "Centre" }
                    onDone: function(x) { pg.setSound("balance", x) }
                }
                SettingSlider {
                    title: "Stereo width"
                    from: 0
                    to: 2
                    stepSize: 0.1
                    value: pg.sound.width !== undefined ? pg.sound.width : 1
                    label: function(x) { return x >= 0.95 && x <= 1.05 ? "As recorded" : Math.round(x * 100) + "%" }
                    onDone: function(x) { pg.setSound("width", x) }
                }
                SettingSwitch { title: "Mono"; detail: "Both ears hear everything"; checked: !!pg.sound.mono; onToggled: function(on) { pg.setSound("mono", on) } }
                SettingSwitch { title: "Crossfeed"; detail: "Softens hard left/right stereo on headphones"; checked: !!pg.sound.crossfeed; divider: false; onToggled: function(on) { pg.setSound("crossfeed", on) } }
            }
            SectionTitle { visible: pg.which === "music" && !!win.musicAccount; text: "Music library" }
            SettingsCard {
                id: libCard
                visible: pg.which === "music" && !!win.musicAccount
                readonly property var st: win.musicStatus || ({})
                readonly property real synced: { var m = 0; (st.libraries || []).forEach(function(l) { m = Math.max(m, l.syncedAt || 0) }); return m }
                Text {
                    topPadding: 10
                    text: libCard.synced > 0 ? Theme.count(libCard.st.songs) + " songs, " + Theme.count(libCard.st.albums) + " albums, " + Theme.count(libCard.st.artists) + " artists on this computer" : "Not copied to this computer yet"
                    color: Theme.text
                    font.pixelSize: Theme.bodyMedium
                }
                Text {
                    visible: libCard.synced > 0
                    text: "Last copied " + new Date(libCard.synced * 1000).toLocaleString(Qt.locale(), Locale.ShortFormat)
                    color: Theme.dim
                    font.pixelSize: Theme.bodySmall
                }
                Row {
                    visible: !!win.musicSync
                    topPadding: 8
                    bottomPadding: 6
                    spacing: 10
                    Spinner { size: 18 }
                    Text { text: win.musicSync && win.musicSync.total > 0 ? "Copying: " + Theme.count(win.musicSync.done) + " of " + Theme.count(win.musicSync.total) : "Copying…"; color: Theme.dim; font.pixelSize: Theme.bodySmall }
                }
                PillButton { visible: !win.musicSync; kind: "text"; pad: 8; text: "Copy the whole library again"; onClicked: win.syncMusic(true) }
                Item { width: 1; height: 6 }
            }
        }
    }
}
