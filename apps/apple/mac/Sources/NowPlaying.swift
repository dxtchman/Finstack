import AppKit
import SwiftUI

/// What plays when the queue runs out (music.radioModes has the same list), and each one's icon.
let radioModes: [(String, String)] = [("off", "Off"), ("sonic", "Sonic"), ("similar", "Similar"), ("continuous", "Continuous"),
                                      ("album", "Album mix"), ("reshuffle", "Reshuffle"), ("random", "Random")]

func radioIcon(_ mode: String) -> String {
    switch mode {
    case "sonic": return "waveform"
    case "similar": return "point.3.connected.trianglepath.dotted"
    case "continuous": return "infinity"
    case "album": return "square.stack"
    case "reshuffle": return "shuffle"
    case "random": return "dice"
    default: return "repeat"
    }
}

/// Now playing, as the phone lays it out for a wide window (and Sonicwave before it): over the cover, large and
/// blurred, the record (or the square cover) with the visualizer's bars round it and Sing and the DJ either side (or
/// the lyrics in its place), and beside it the song in its colours, like and dislike, the waveform moving with the
/// music, the controls with waves round the play button, and the radios; the tools along the bottom. While it shows
/// and music plays, the Mac doesn't sleep (Settings: Keep the screen on).
struct NowPlayingPage: View {
    @EnvironmentObject var model: AppModel
    @StateObject private var viz = LiveViz()
    @State private var colors: [Color] = []
    /// The song's own colours (Sonicwave's song gradient: music.palette "song") for the waveform and the rings.
    @State private var songColors: [RGB] = []
    /// The song's waveform shaped for the moving waveform, and the song before's (for a blend).
    @State private var wave: [Double]?
    @State private var prevWave: [Double]?
    @State private var showLyrics = false
    @State private var automixOpen = false
    @State private var lines: [JSON] = []
    @State private var timed = false
    @State private var lyricsSource = ""

    var body: some View {
        let song = model.song
        let main = colors.first ?? G.accent
        let palette: [RGB] = songColors.count >= 3 ? songColors : {
            let c = colors.map { RGB($0) }
            let m = c.first ?? RGB(G.accent)
            return [m, c.count > 1 ? c[1] : m, c.count > 2 ? c[2] : (c.count > 1 ? c[1] : m)]
        }()
        let awake = model.playing && (model.musicSettings["keepScreenOn"] == nil || model.musicSettings.b("keepScreenOn"))
        GeometryReader { g in
            let side = coverSide(g.size)
            VStack(spacing: 0) {
                NowPlayingTop(main: main)
                if let song {
                    Spacer(minLength: 8)
                    HStack(alignment: .center, spacing: 44) {
                        ZStack {
                            if showLyrics && !lines.isEmpty {
                                LyricsView(lines: lines, timed: timed, source: lyricsSource, accent: main, song: song, palette: palette)
                                    .frame(width: side + 120, height: side)
                                    .transition(.opacity)
                            } else {
                                CoverWithSides(song: song, side: side, main: main, palette: palette, hasLyrics: !lines.isEmpty,
                                               showLyrics: $showLyrics)
                                    .transition(.opacity)
                            }
                        }
                        .animation(.easeOut(duration: 0.3), value: showLyrics)
                        NowPlayingControls(song: song, colors: colors, palette: palette, wave: wave, prevWave: prevWave, lines: lines,
                                           timed: timed, showLyrics: $showLyrics)
                            .frame(width: min(480, max(360, g.size.width - side - 260)))
                    }
                    .frame(maxWidth: .infinity)
                    Spacer(minLength: 8)
                    NowPlayingTools(main: main, hasLyrics: !lines.isEmpty, showLyrics: $showLyrics, automixOpen: $automixOpen)
                        .frame(maxWidth: 720)
                        .padding(.bottom, 20)
                } else {
                    Spacer()
                    Text("Nothing is playing.").font(.bodyLarge).foregroundStyle(.white.opacity(0.62))
                    Spacer()
                }
            }
            .padding(.horizontal, 28)
            .frame(width: g.size.width, height: g.size.height)
        }
        .overlay {
            if automixOpen { AutomixSheet { automixOpen = false }.transition(.opacity) }
        }
        .animation(.easeOut(duration: 0.18), value: automixOpen)
        .background { NowPlayingBackdrop(cover: song?.image, main: main) }
        .environmentObject(viz)
        .task(id: song?.image) {
            let c = await CoverPalette.colors(song?.image)
            withAnimation(.easeInOut(duration: 0.6)) {
                colors = c
                songColors = CoverPalette.song(song?.image)
            }
        }
        .task(id: song?.id) { await loadLyrics() }
        .task(id: song?.id) { await loadWave() }
        .onAppear { viz.run(playing: model.playing); ScreenAwake.set(awake) }
        .onChange(of: model.playing) { _, on in viz.run(playing: on) }
        .onChange(of: awake) { _, on in ScreenAwake.set(on) }
        .onDisappear { viz.stop(); ScreenAwake.set(false) }
    }

    private func loadWave() async {
        prevWave = wave
        wave = nil
        guard let song = model.song, let account = model.musicAccount, !song.b("radio") else { return }
        let r = try? await Core.shared.obj("music.waveform", ["accountId": account, "id": song.id])
        guard !Task.isCancelled, model.song?.id == song.id else { return }
        let shaped = (r?["shaped"] as? [NSNumber])?.map { $0.doubleValue }
        wave = shaped?.isEmpty == false ? shaped : nil
    }

    /// As large as fits beside the controls and between the top and the tools.
    private func coverSide(_ size: CGSize) -> CGFloat {
        let byHeight = size.height - 210
        let byWidth = size.width - 56 - 44 - 400 - 120
        return max(220, min(560, min(byHeight, byWidth)))
    }

    private func loadLyrics() async {
        lines = []
        timed = false
        lyricsSource = ""
        guard let song = model.song, let account = model.musicAccount, !song.b("radio") else {
            showLyrics = false
            return
        }
        let r = try? await Core.shared.obj("music.lyrics", ["accountId": account, "id": song.id])
        guard !Task.isCancelled else { return }
        lines = r?.a("lines") ?? []
        timed = r?.b("timed") ?? false
        lyricsSource = r?.s("source") ?? ""
        if lines.isEmpty { showLyrics = false }
    }
}

/// The cover, large and blurred, behind everything, dimmed so the words stay clear.
struct NowPlayingBackdrop: View {
    let cover: URL?
    let main: Color

    var body: some View {
        GeometryReader { g in
            ZStack {
                Color(hex: "#0B0D14")
                LinearGradient(colors: [main.opacity(0.35), .clear], startPoint: .top, endPoint: .bottom)
                if let cover {
                    CoverWash(url: cover, size: g.size, scale: 1.8, blur: 100).opacity(0.9)
                }
                LinearGradient(colors: [.black.opacity(0.30), .black.opacity(0.55), .black.opacity(0.82)], startPoint: .top, endPoint: .bottom)
            }
        }
        .ignoresSafeArea()
    }
}

/// Close, where it's playing from and as what, and the ⋮ menu.
struct NowPlayingTop: View {
    @EnvironmentObject var model: AppModel
    let main: Color

    var body: some View {
        let song = model.song ?? [:]
        HStack(spacing: 0) {
            FloatingIcon(icon: "chevron.down", size: 42, iconSize: 18, label: "Close (Esc)") { model.back() }
            VStack(spacing: 2) {
                Text(from(song)).font(.labelMedium).tracking(2).foregroundStyle(.white.opacity(0.62)).lineLimit(1)
                if !model.music.s("format").isEmpty {
                    Text(model.music.s("format").uppercased()).font(.labelSmall).tracking(1.5).foregroundStyle(.white.opacity(0.3)).lineLimit(1)
                }
            }
            .frame(maxWidth: .infinity)
            DevicesButton().padding(.trailing, 10)
            FloatingIcon(icon: "ellipsis", size: 42, iconSize: 17, label: "More") {}
                .allowsHitTesting(false)
                .overlay {
                    Color.clear.contentShape(Circle())
                        .opensMenu { menu(song) }
                }
        }
        .padding(.top, 10)
    }

    private func from(_ song: JSON) -> String {
        if song.b("radio") { return "INTERNET RADIO  •  LIVE" }
        // With the DJ on, the set it's playing (as Sonicwave's tag: "DJ • ON REPEAT").
        if model.music.b("dj") && !model.music.s("djSet").isEmpty { return "DJ  •  " + model.music.s("djSet").uppercased() }
        if song.id.hasPrefix("local:") || song["path"] != nil { return "ON THIS MAC" }
        let account = model.accounts.first { $0.id == (model.musicAccount ?? "") }
        let kind = account?.o("server").s("kindName") ?? ""
        return (kind.isEmpty ? "SERVER" : kind.uppercased()) + "  •  STREAMING"
    }

    private func menu(_ song: JSON) -> [MenuEntry] {
        var e: [MenuEntry] = []
        if !song.s("albumId").isEmpty { e.append(MenuEntry("Go to album", "square.stack") { model.open(.album(song.s("albumId"))) }) }
        if let artist = song.a("albumArtists").first, !artist.id.isEmpty {
            e.append(MenuEntry("Go to artist", "person") { model.open(.artist(artist.id)) })
        }
        if !song.b("radio") {
            e.append(MenuEntry("Song radio", "dot.radiowaves.left.and.right") { model.openRadio(song, instant: false) })
            e.append(MenuEntry("Sonic radio", "waveform") { model.openSonicRadio(song) })
            e.append(MenuEntry("Instant mix", "sparkles") { model.openRadio(song, instant: true) })
            e.append(MenuEntry("Add to playlist…", "text.badge.plus") { model.dialog = Dialog(kind: .playlists([song.id])) })
        }
        e.append(MenuEntry("Sound settings", "slider.horizontal.3") { model.open(.settings("music")) })
        e.append(MenuEntry("Copy the song's name", "doc.on.doc") {
            NSPasteboard.general.clearContents()
            NSPasteboard.general.setString("\(song.s("name")) — \(song.artistLine)", forType: .string)
        })
        return e
    }
}

/// A round of floating glass with an icon (the player's controls over the cover).
struct FloatingIcon: View {
    let icon: String
    var size: CGFloat = 46
    var iconSize: CGFloat = 20
    var tint: Color = .white
    var label = ""
    /// On: brighter glass with a stronger edge, the icon full white.
    var on = false
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            Image(systemName: icon).font(.system(size: iconSize, weight: .semibold)).foregroundStyle(on ? .white : tint)
                .frame(width: size, height: size)
                .floatingGlass(Circle(), tint: on ? 0.22 : 0.07)
                .overlay { if on { GlassEdge(shape: Circle(), strength: 1.4) } }
        }
        .buttonStyle(PressStyle())
        .hoverGlow()
        .help(label)
        .accessibilityLabel(label)
    }
}

/// The cover as Sonicwave shows it, with Sing and the DJ either side of its foot: a record that spins while the song
/// plays, or the square cover, with the visualizer round it (a ring of bars round the record, a border of bars round
/// the square) when it's on. Click to switch between the record and the square; right-click for the visualizer.
/// With the DJ on, its button switches it up (right-click it to stop the DJ).
struct CoverWithSides: View {
    @EnvironmentObject var model: AppModel
    @EnvironmentObject var viz: LiveViz
    let song: JSON
    let side: CGFloat
    let main: Color
    let palette: [RGB]
    let hasLyrics: Bool
    @Binding var showLyrics: Bool
    @State private var switching = false

    var body: some View {
        let singing = model.music["vocals"] != nil && model.music.d("vocals") < 0.999
        let dj = model.music.b("dj")
        let disc = model.musicSettings["discArt"] == nil || model.musicSettings.b("discArt")
        let pulse = model.musicSettings["vizPulse"] == nil || model.musicSettings.b("vizPulse")
        let inner = pulse ? side - 28 : side
        let corner: CGFloat = 18
        HStack(alignment: .bottom, spacing: 12) {
            // Sing needs the words: without them the button is greyed out and says why.
            SideButton(icon: "mic.fill", label: "Sing", on: singing, color: main, dimmed: !hasLyrics && !singing) {
                if !singing && !hasLyrics {
                    model.say("This song is not available for Sing mode because it has no lyrics available.")
                    return
                }
                Task { _ = try? await Core.shared.obj("music.sing", ["on": !singing]) }
                if !singing { showLyrics = true }
            }
            ZStack {
                if pulse {
                    VizRing(viz: viz, side: inner, round: disc, corner: corner, palette: palette)
                        .frame(width: side + 28, height: side + 28)
                }
                ZStack {
                    SpinningDisc(url: song.image, playing: model.playing, speed: model.music["speed"] == nil ? 1 : model.music.d("speed"))
                        .opacity(disc ? 1 : 0)
                    RemoteImage(url: song.image, placeholder: "music.note")
                        .clipShape(RoundedRectangle(cornerRadius: corner, style: .continuous))
                        .opacity(disc ? 0 : 1)
                }
                .frame(width: inner, height: inner)
                .animation(.easeInOut(duration: 0.3), value: disc)
                .contentShape(Rectangle())
                .onTapGesture { model.setMusicSetting("discArt", !disc) }
                .contextMenu {
                    Button(disc ? "Show the square cover" : "Show the record") { model.setMusicSetting("discArt", !disc) }
                    Button(pulse ? "Turn the visualizer off" : "Turn the visualizer on") { model.setMusicSetting("vizPulse", !pulse) }
                }
                .help("Click for the record or the square cover; right-click for the visualizer")
            }
            .frame(width: side, height: side)
            SideButton(icon: "waveform", label: !dj ? "Start DJ" : switching ? "Switching…" : "Switch It Up", on: dj, color: main) {
                guard let account = model.musicAccount else { return }
                if !dj {
                    model.command("music.dj", ["accountId": account, "on": true])
                } else if !switching {
                    switching = true
                    Task {
                        do {
                            let r = try await Core.shared.obj("music.dj.switch")
                            if r["playing"] != nil { model.music = r }
                        } catch {
                            model.say(error.localizedDescription)
                        }
                        switching = false
                    }
                }
            }
            .contextMenu {
                if dj, let account = model.musicAccount {
                    Button("Stop the DJ") { model.command("music.dj", ["accountId": account, "on": false]) }
                }
            }
            .help(dj ? "A different kind of set right away (right-click to stop the DJ)" : "Start the DJ")
        }
    }
}

/// Sing and the DJ: an icon in glass over its name.
struct SideButton: View {
    let icon: String
    let label: String
    let on: Bool
    let color: Color
    var dimmed = false
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            VStack(spacing: 4) {
                // On: bright glass with a strong edge; the icon and the word full white.
                Image(systemName: icon).font(.system(size: 21, weight: .semibold)).foregroundStyle(on ? .white : .white.opacity(0.82))
                    .frame(width: 50, height: 50)
                    .floatingGlass(Circle(), tint: on ? 0.24 : 0.08)
                    .overlay { if on { GlassEdge(shape: Circle(), strength: 1.5) } }
                Text(label).font(.labelMedium).fontWeight(on ? .semibold : .medium)
                    .foregroundStyle(on ? .white : .white.opacity(0.62)).lineLimit(1).fixedSize()
            }
            .frame(minWidth: 60)
            .opacity(dimmed ? 0.38 : 1)
        }
        .buttonStyle(PressStyle())
        .hoverGlow()
    }
}

/// The song in its colours, like and dislike, the slider and times, and the transport.
struct NowPlayingControls: View {
    @EnvironmentObject var model: AppModel
    let song: JSON
    let colors: [Color]
    let palette: [RGB]
    let wave: [Double]?
    let prevWave: [Double]?
    let lines: [JSON]
    let timed: Bool
    @Binding var showLyrics: Bool

    var body: some View {
        let main = colors.first ?? G.accent
        let second = colors.count > 1 ? colors[1] : main
        let artistId = song.a("albumArtists").first?.id ?? ""
        VStack(alignment: .leading, spacing: 0) {
            if !lines.isEmpty && !showLyrics {
                LyricLine(lines: lines, timed: timed)
                    .onTapGesture { showLyrics = true }
                    .padding(.bottom, 10)
            }
            Text(song.s("name")).font(.system(size: 30, weight: .bold)).tracking(-0.4)
                .foregroundStyle(LinearGradient(colors: [main, second], startPoint: .leading, endPoint: .trailing))
                .lineLimit(2)
            LinkText(text: song.artistLine, color: .white, enabled: !artistId.isEmpty) { model.open(.artist(artistId)) }
                .padding(.top, 4)
            if !song.s("album").isEmpty {
                LinkText(text: song.s("album"), color: .white.opacity(0.62), enabled: !song.s("albumId").isEmpty) {
                    model.open(.album(song.s("albumId")))
                }
            }
            ActionRow(song: song, main: main).padding(.top, 16)
            SeekBar(song: song, main: main, palette: palette, wave: wave, prevWave: prevWave).padding(.top, 12)
            Transport(main: main, palette: palette).padding(.top, 6)
        }
    }
}

/// A line that opens a page when clicked (the artist, the album).
struct LinkText: View {
    let text: String
    let color: Color
    var enabled = true
    let action: () -> Void
    @State private var hovering = false

    var body: some View {
        Text(text).font(.titleMedium).foregroundStyle(color).lineLimit(1)
            .underline(hovering && enabled)
            .contentShape(Rectangle())
            .onHover { hovering = $0 }
            .onTapGesture { if enabled { action() } }
    }
}

/// The line being sung (click for all of them).
struct LyricLine: View {
    @EnvironmentObject var model: AppModel
    let lines: [JSON]
    let timed: Bool

    var body: some View {
        TimelineView(.periodic(from: .now, by: 0.25)) { _ in
            let pos = model.position()
            let current = timed ? (lines.lastIndex { $0.i("timeMs") >= 0 && Double($0.i("timeMs")) <= pos } ?? -1) : -1
            let text = current >= 0 ? lines[current].s("text") : (lines.first { !$0.s("text").isEmpty }?.s("text") ?? "")
            HStack(spacing: 8) {
                Text("♪").font(.titleMedium)
                Text(text.isEmpty ? "♪" : text).font(.titleMedium).lineLimit(1)
            }
            .foregroundStyle(.white.opacity(0.62))
            .contentShape(Rectangle())
            .help("Show the lyrics")
        }
    }
}

/// Dislike, block · add to a playlist, like.
struct ActionRow: View {
    @EnvironmentObject var model: AppModel
    let song: JSON
    let main: Color

    var body: some View {
        let radio = song.b("radio")
        let liked = model.isFavorite(song)
        HStack(spacing: 10) {
            if !radio {
                // Less of this: left out of the mixes and radio, and on to the next song.
                FloatingIcon(icon: "hand.thumbsdown", label: "Dislike") {
                    model.block(song, artist: false)
                    model.command("music.next")
                }
                FloatingIcon(icon: "nosign", label: "Block the artist") { askBlock() }
            }
            Spacer()
            if !radio {
                FloatingIcon(icon: "plus.circle", label: "Add to a playlist") { model.dialog = Dialog(kind: .playlists([song.id])) }
                FloatingIcon(icon: liked ? "heart.fill" : "heart", label: liked ? "Liked" : "Like", on: liked) {
                    model.setFavorite(song)
                }
            }
        }
    }

    private func askBlock() {
        let artist = song.artistLine.components(separatedBy: ", ").first ?? ""
        let s = song
        model.dialog = Dialog(kind: .confirm(title: "Block \(artist)?",
                                             text: "Their songs won't play in your mixes, song radio or the DJ's sets. You can undo it on the taste page.",
                                             button: "Block", action: {
            model.block(s, artist: true)
            model.command("music.next")
        }))
    }
}

/// The seek bar, as Sonicwave has it: the song's waveform moving with the music when the analyzer has measured it
/// (else the glass slider), the times under it; LIVE for internet radio. While you drag, the time is the song's
/// colour; after letting go it shows where you let go until the song is there. During a blend, what kind it is.
struct SeekBar: View {
    @EnvironmentObject var model: AppModel
    @EnvironmentObject var viz: LiveViz
    let song: JSON
    let main: Color
    let palette: [RGB]
    let wave: [Double]?
    let prevWave: [Double]?
    @State private var dragging: Double?
    @State private var pending: Double?
    @State private var pendingAt = Date.distantPast

    var body: some View {
        TimelineView(.periodic(from: .now, by: 0.25)) { _ in
            let pos = model.position()
            if song.b("radio") {
                Text("LIVE  ·  \(clock(Int(pos)))").font(.labelLarge).foregroundStyle(main).padding(.vertical, 12)
            } else {
                let duration = max(1, model.music.d("durationMs"))
                // After a seek: where you let go, until the song is there (2.5 s at most).
                let waiting = pending.flatMap { p in abs(pos - p) < 1500 || Date().timeIntervalSince(pendingAt) > 2.5 ? nil : p }
                let shown = dragging ?? waiting ?? pos
                let blend = viz.blend
                let blending = blend != nil && blend?.s("toEntryId") == model.music.s("entryId") && prevWave != nil
                let morph = blending ? (blend?.d("progress") ?? 1) : 1
                VStack(spacing: 2) {
                    if let wave {
                        WaveBar(viz: viz, wave: wave, progress: min(1, shown / duration), played: dragging != nil ? min(1, pos / duration) : nil,
                                moving: model.playing, from: blending ? prevWave : nil, morph: morph, palette: palette,
                                onChange: { dragging = $0 * duration },
                                onDone: {
                                    let v = dragging ?? pos
                                    pending = v
                                    pendingAt = Date()
                                    model.command("music.seek", ["positionMs": Int(v)])
                                    dragging = nil
                                })
                    } else {
                        GlassSlider(value: min(shown, duration), range: 0...duration, accent: main,
                                    onChange: { dragging = $0 },
                                    onCommit: { v in
                                        model.command("music.seek", ["positionMs": Int(v)])
                                        dragging = nil
                                    })
                    }
                    HStack {
                        Text(clock(Int(shown))).font(.labelLarge.monospacedDigit())
                            .foregroundStyle(dragging != nil ? (palette.first ?? RGB.white).color() : .white.opacity(0.62))
                            .fontWeight(dragging != nil ? .bold : .regular)
                        Spacer()
                        if blending, morph < 1, let blend {
                            Text(blendLabel(blend)).font(.labelMedium).fontWeight(.semibold)
                                .foregroundStyle((palette.first ?? RGB.white).color(max(0.3, min(1, 1 - morph * morph))))
                            Spacer()
                        }
                        Text("-" + clock(Int(max(0, duration - shown)))).font(.labelLarge.monospacedDigit())
                            .foregroundStyle(.white.opacity(0.62))
                    }
                }
            }
        }
    }
}

/// Shuffle, previous, play/pause in a large white circle, next, and repeat (hold it, or right-click, for the radios).
struct Transport: View {
    @EnvironmentObject var model: AppModel
    let main: Color
    let palette: [RGB]

    var body: some View {
        let m = model.music
        let shuffle = m.b("shuffle")
        HStack(spacing: 0) {
            TransportButton(icon: "shuffle", size: 22, tint: shuffle ? .white : .white.opacity(0.62), label: shuffle ? "Shuffle on" : "Shuffle off", on: shuffle) {
                model.command("music.setShuffle", ["on": !shuffle], thenQueue: true)
            }
            Spacer()
            TransportButton(icon: "backward.fill", size: 30, tint: .white, label: "Previous") { model.command("music.previous") }
            Spacer()
            PlayButton(palette: palette)
            Spacer()
            TransportButton(icon: "forward.fill", size: 30, tint: .white.opacity(m.b("hasNext") ? 1 : 0.35), label: "Next") {
                model.command("music.next")
            }
            .disabled(!m.b("hasNext"))
            Spacer()
            RepeatButton(main: main)
        }
    }
}

struct TransportButton: View {
    let icon: String
    let size: CGFloat
    let tint: Color
    var label = ""
    /// On (shuffle): a lens of bright glass behind it.
    var on = false
    let action: () -> Void
    @State private var hovering = false

    var body: some View {
        Button(action: action) {
            Image(systemName: icon).font(.system(size: size, weight: .semibold)).foregroundStyle(tint)
                .frame(width: size + 26, height: size + 26)
                .background(Circle().fill(Color.white.opacity(on ? (hovering ? 0.25 : 0.20) : hovering ? 0.08 : 0)))
                .overlay { if on { GlassEdge(shape: Circle(), strength: 1.2) } }
                .contentShape(Circle())
        }
        .buttonStyle(PressStyle())
        .onHover { hovering = $0 }
        .help(label)
        .accessibilityLabel(label)
    }
}

/// Play and pause: a large lens of glass (white 16 % with the bright edge) and a white icon, with Sonicwave's waves
/// round it, swirling with the music, and swelling a little with the bass (right-click to turn them off or on).
struct PlayButton: View {
    @EnvironmentObject var model: AppModel
    @EnvironmentObject var viz: LiveViz
    let palette: [RGB]

    var body: some View {
        let pulse = model.musicSettings["vizPulse"] == nil || model.musicSettings.b("vizPulse")
        let ring = pulse && model.playing
        ZStack {
            if ring { PlayRing(viz: viz, button: 80, palette: palette).frame(width: 120, height: 120) }
            glassButton.scaleEffect(1 + 0.05 * (ring ? viz.bass : 0))
        }
        .frame(width: 96, height: 96)
        .contextMenu {
            Button(pulse ? "Turn the visualizer off" : "Turn the visualizer on") { model.setMusicSetting("vizPulse", !pulse) }
        }
    }

    private var glassButton: some View {
        Button { model.command("music.toggle") } label: {
            ZStack {
                if model.music.b("buffering") {
                    ProgressView().controlSize(.regular).tint(.white)
                } else {
                    Image(systemName: model.playing ? "pause.fill" : "play.fill").font(.system(size: 32, weight: .bold))
                        .foregroundStyle(.white)
                        .offset(x: model.playing ? 0 : 2)
                }
            }
            .frame(width: 80, height: 80)
            .background(Circle().fill(Color.white.opacity(0.16)))
            .overlay(GlassEdge(shape: Circle(), strength: 1.3))
            .clipShape(Circle())
            .contentShape(Circle())
            // A soft shadow round it, kept out from under the clear glass.
            .background(
                Circle().fill(Color.black.opacity(0.45)).blur(radius: 12).offset(y: 6)
                    .mask(
                        ZStack {
                            Rectangle().frame(width: 200, height: 200)
                            Circle().frame(width: 80, height: 80).blendMode(.destinationOut)
                        }
                        .compositingGroup()
                    )
            )
        }
        .buttonStyle(PressStyle())
        .hoverGlow()
        .help(model.playing ? "Pause (Space)" : "Play (Space)")
        .accessibilityLabel(model.playing ? "Pause" : "Play")
    }
}

/// Repeat; hold it (or right-click) for what plays when the queue runs out. A radio only runs with repeat off, so
/// picking one turns repeat off and the button shows the radio.
struct RepeatButton: View {
    @EnvironmentObject var model: AppModel
    let main: Color
    @State private var frame: CGRect = .zero

    var body: some View {
        let repeatMode = model.music.s("repeat").isEmpty ? "off" : model.music.s("repeat")
        let radio = model.musicSettings.s("radioMode").isEmpty ? "off" : model.musicSettings.s("radioMode")
        let radioOn = radio != "off" && repeatMode == "off"
        let icon = repeatMode == "one" ? "repeat.1" : radioOn ? radioIcon(radio) : "repeat"
        let label: String = {
            switch repeatMode {
            case "one": return "repeat 1"
            case "all": return "repeat"
            default: return radioOn ? (radioModes.first { $0.0 == radio }?.1 ?? "radio") : "hold"
            }
        }()
        let lit = repeatMode != "off" || radioOn
        VStack(spacing: 2) {
            Image(systemName: icon).font(.system(size: 22, weight: .semibold))
                .foregroundStyle(lit ? .white : .white.opacity(0.62))
            Text(label).font(.labelSmall).fontWeight(lit ? .semibold : .regular).foregroundStyle(lit ? .white : .white.opacity(0.62))
        }
        .frame(width: 60, height: 52)
        // On: a lens of bright glass behind it.
        .background(Capsule().fill(Color.white.opacity(lit ? 0.20 : 0)))
        .overlay { if lit { GlassEdge(shape: Capsule(), strength: 1.2) } }
        .contentShape(Rectangle())
        .background(GeometryReader { g in
            Color.clear
                .onAppear { frame = g.frame(in: .named("window")) }
                .onChange(of: g.size) { _, _ in frame = g.frame(in: .named("window")) }
        })
        .onTapGesture { model.cycleRepeat() }
        .onLongPressGesture(minimumDuration: 0.45) { openRadios(radio, repeatMode) }
        .contextMenu {
            ForEach(radioModes.indices, id: \.self) { i in
                Button { pick(radioModes[i].0, repeatMode) } label: {
                    Label(radioModes[i].1, systemImage: radioModes[i].0 == radio ? "checkmark" : radioIcon(radioModes[i].0))
                }
            }
        }
        .help("Repeat (hold for radio)")
    }

    private func openRadios(_ radio: String, _ repeatMode: String) {
        var entries = radioModes.map { m in
            MenuEntry(m.1, radioIcon(m.0), chosen: m.0 == radio) { pick(m.0, repeatMode) }
        }
        if let song = model.song, !song.b("radio") {
            entries.append(MenuEntry("Song radio from this song", "dot.radiowaves.left.and.right") { model.openRadio(song, instant: false) })
            entries.append(MenuEntry("Sonic radio from this song", "waveform") { model.openSonicRadio(song) })
        }
        model.menu = MenuRequest(anchor: CGPoint(x: frame.maxX, y: frame.minY), entries: entries)
    }

    private func pick(_ mode: String, _ repeatMode: String) {
        model.setMusicSetting("radioMode", mode)
        if mode != "off" && repeatMode != "off" { model.command("music.setRepeat", ["mode": "off"]) }
    }
}

/// The tools along the bottom, in a capsule of glass: Lyrics, EQ, Sleep, Speed, Automix, Queue.
struct NowPlayingTools: View {
    @EnvironmentObject var model: AppModel
    let main: Color
    let hasLyrics: Bool
    @Binding var showLyrics: Bool
    @Binding var automixOpen: Bool

    var body: some View {
        let sleep = model.music.o("sleep")
        let speed = model.music["speed"] == nil ? 1 : model.music.d("speed")
        let automix = model.musicSettings.b("automix")
        let left = sleep.i("leftMs")
        let sleepLabel = sleep.isEmpty ? "Sleep" : sleep.b("endOfSong") ? "End" : left >= 60_000 ? "\((left + 59_999) / 60_000) min" : clock(left)
        let eqOn = model.musicSettings.o("sound").o("eq").b("on")
        let pitched = model.music["pitch"] != nil && abs(model.music.d("pitch") - 1) > 0.001
        HStack(spacing: 0) {
            ToolButton(icon: "quote.bubble", label: "Lyrics", on: showLyrics, color: main, enabled: hasLyrics) { showLyrics.toggle() }
            ToolButton(icon: "slider.vertical.3", label: "EQ", on: eqOn, color: main) { model.open(.settings("music")) }
            ToolButton(icon: "timer", label: sleepLabel, on: !sleep.isEmpty, color: main) {}
                .allowsHitTesting(false)
                .overlay { Color.clear.contentShape(Rectangle()).opensMenu { sleepMenu(on: !sleep.isEmpty) } }
            ToolButton(icon: "speedometer", label: abs(speed - 1) > 0.001 ? speedWord(speed) : "Speed",
                       on: abs(speed - 1) > 0.001 || pitched, color: main) {}
                .allowsHitTesting(false)
                .overlay { Color.clear.contentShape(Rectangle()).opensMenu { speedMenu(speed) } }
            // Automix on or off, with a word about it; hold it (or right-click) for its options, as Sonicwave has it.
            ToolButton(icon: "infinity", label: "Automix", on: automix, color: main) {}
                .allowsHitTesting(false)
                .overlay {
                    Color.clear.contentShape(Rectangle())
                        .onTapGesture {
                            model.setMusicSetting("automix", !automix)
                            model.say(automix ? "Automix off" : "Automix on (hold the button, or right-click it, for styles and options)")
                        }
                        .onLongPressGesture(minimumDuration: 0.45) { automixOpen = true }
                        .contextMenu { Button("Automix options…") { automixOpen = true } }
                        .help("Automix (hold or right-click for its options)")
                }
            ToolButton(icon: "list.bullet", label: "Queue", on: false, color: main) { model.open(.queue) }
        }
        .padding(.horizontal, 8).padding(.vertical, 4)
        .floatingGlass(Capsule(), tint: 0.05)
    }

    private func sleepMenu(on: Bool) -> [MenuEntry] {
        var e = [15, 30, 45, 60, 90].map { m in
            MenuEntry("\(m) min", "moon") { setSleep(["minutes": m]) }
        }
        e.append(MenuEntry("End of song", "music.note", chosen: model.music.o("sleep").b("endOfSong")) { setSleep(["endOfSong": true]) })
        if on { e.append(MenuEntry("Turn off", "xmark") { setSleep(["minutes": 0]) }) }
        return e
    }

    private func setSleep(_ p: JSON) {
        var params = p
        params["fade"] = true
        model.command("music.sleep", params)
    }

    private func speedMenu(_ speed: Double) -> [MenuEntry] {
        [0.75, 1.0, 1.25, 1.5, 2.0].map { v in
            MenuEntry(v == 1 ? "1×" : "\(String(format: "%g", v))×", nil, chosen: abs(speed - v) < 0.01) {
                model.setMusicSetting("speed", v)
            }
        }
    }
}

/// Automix's options from the player (hold or right-click its button), as Sonicwave has them: a panel of glass over
/// the player with the rows as the core words them (Music's settings have the same). A click outside, Escape or Done
/// closes it; a choice's menu opens over it.
struct AutomixSheet: View {
    let close: () -> Void

    var body: some View {
        ZStack {
            Color.black.opacity(0.35).ignoresSafeArea()
                .contentShape(Rectangle())
                .onTapGesture { close() }
            VStack(alignment: .leading, spacing: 10) {
                Text("Automix").font(.titleLarge).foregroundStyle(G.text)
                AutomixRows()
                HStack {
                    Spacer()
                    GlassPill(text: "Done") { close() }
                        .keyboardShortcut(.cancelAction)
                }
                .padding(.top, 6)
            }
            .padding(22)
            .frame(width: 480)
            .floatingGlass(RoundedRectangle(cornerRadius: 26, style: .continuous), tint: 0.55)
        }
    }
}

/// "1.25×", "1.5×", "0.75×".
func speedWord(_ speed: Double) -> String {
    var s = String(format: "%.2f", speed)
    while s.hasSuffix("0") { s.removeLast() }
    if s.hasSuffix(".") { s.removeLast() }
    return s + "×"
}

/// One of the tools: an icon over its name. On, a lens of bright glass behind it with the icon and name full white
/// and bolder, so it can't be missed; off, a quieter white.
struct ToolButton: View {
    let icon: String
    let label: String
    let on: Bool
    let color: Color
    var enabled = true
    let action: () -> Void
    @State private var hovering = false

    var body: some View {
        let lit = on && enabled
        let tint: Color = !enabled ? .white.opacity(0.3) : lit ? .white : .white.opacity(0.62)
        Button(action: action) {
            VStack(spacing: 3) {
                Image(systemName: icon).font(.system(size: 20, weight: lit ? .semibold : .medium))
                    .frame(height: 24)
                Text(label).font(.labelMedium).fontWeight(lit ? .semibold : .medium).lineLimit(1)
            }
            .foregroundStyle(tint)
            .frame(maxWidth: .infinity)
            .padding(.vertical, 6)
            .background(Capsule().fill(Color.white.opacity(lit ? (hovering ? 0.25 : 0.20) : hovering && enabled ? 0.08 : 0)))
            .overlay { if lit { GlassEdge(shape: Capsule(), strength: 1.2) } }
            .contentShape(Rectangle())
        }
        .buttonStyle(PressStyle())
        .disabled(!enabled)
        .onHover { hovering = $0 }
    }
}

/// Lyrics in place of the cover: timed ones follow the song (click a line to go there); words-only ones just scroll.
struct LyricsView: View {
    @EnvironmentObject var model: AppModel
    let lines: [JSON]
    let timed: Bool
    let source: String
    let accent: Color
    var song: JSON = [:]
    var palette: [RGB] = []
    @State private var current = -1
    /// The lines picked to share (up to LyricShare.maxLines), and Select before any is picked.
    @State private var picked: [Int] = []
    @State private var selecting = false
    @State private var busy = false

    private var picking: Bool { !picked.isEmpty || selecting }

    private func toggle(_ i: Int) {
        if let at = picked.firstIndex(of: i) { picked.remove(at: at) }
        else if picked.count < LyricShare.maxLines && !lines[i].s("text").isEmpty { picked.append(i) }
        else if picked.count >= LyricShare.maxLines { model.say("Up to \(LyricShare.maxLines) lines") }
    }

    private var pickedLines: [String] { picked.sorted().map { lines[$0].s("text") } }

    private func shareCard() async {
        busy = true
        defer { busy = false }
        let title = song.s("name"), artist = song.artistLine
        var cover: NSImage?
        if let url = song.image { cover = await ImageStore.shared.load(url) }
        let text = LyricShare.text(pickedLines, title: title, artist: artist)
        let image = LyricShare.card(pickedLines, title: title, artist: artist, cover: cover, tones: palette)
        LyricShare.present(image: image, text: text)
        picked = []
        selecting = false
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            ScrollViewReader { proxy in
                ScrollView(.vertical, showsIndicators: false) {
                    LazyVStack(alignment: .leading, spacing: 0) {
                        ForEach(Array(lines.enumerated()), id: \.offset) { i, line in
                            let now = i == current
                            let past = timed && i < current
                            let on = picked.contains(i)
                            Text(line.s("text").isEmpty ? "♪" : line.s("text"))
                                .font(.system(size: timed ? 26 : 18, weight: now || on ? .bold : .semibold))
                                .foregroundStyle(on ? Color.white : now ? accent : past ? Color.white.opacity(0.55) : timed ? Color.white.opacity(0.35) : Color.white)
                                .frame(maxWidth: .infinity, alignment: .leading)
                                .padding(.vertical, timed ? 8 : 3)
                                .padding(.horizontal, on ? 10 : 0)
                                .background(RoundedRectangle(cornerRadius: 14).fill(accent.opacity(on ? 0.30 : 0)))
                                .overlay(RoundedRectangle(cornerRadius: 14).stroke(accent.opacity(on ? 0.55 : 0), lineWidth: 1))
                                .contentShape(Rectangle())
                                .onTapGesture {
                                    if picking { toggle(i) }
                                    else if timed && line.i("timeMs") >= 0 { model.command("music.seek", ["positionMs": line.i("timeMs")]) }
                                }
                                .contextMenu { Button(on ? "Unselect this line" : "Select this line to share") { toggle(i) } }
                                .id(i)
                                .animation(.easeOut(duration: 0.25), value: now)
                        }
                    }
                    .padding(.vertical, 24)
                }
                .mask(LinearGradient(stops: [.init(color: .clear, location: 0), .init(color: .black, location: 0.08),
                                             .init(color: .black, location: 0.92), .init(color: .clear, location: 1)],
                                     startPoint: .top, endPoint: .bottom))
                .onChange(of: current) { _, c in
                    if c >= 0 { withAnimation(.easeInOut(duration: 0.4)) { proxy.scrollTo(max(0, c - 2), anchor: .top) } }
                }
            }
            HStack(spacing: 8) {
                if picking {
                    Text(picked.isEmpty ? "Pick up to \(LyricShare.maxLines) lines" : "\(picked.count) of \(LyricShare.maxLines) lines")
                        .font(.labelMedium).foregroundStyle(G.dim)
                } else if source == "lrclib" || source == "server" {
                    Text(source == "lrclib" ? "Lyrics from LRCLIB" : "Lyrics from your server").font(.labelSmall).foregroundStyle(G.dim)
                }
                Spacer()
                if picking {
                    Chip(text: "Cancel", small: true) { picked = []; selecting = false }
                    if !picked.isEmpty {
                        Chip(text: "Copy text", small: true) {
                            NSPasteboard.general.clearContents()
                            NSPasteboard.general.setString(LyricShare.text(pickedLines, title: song.s("name"), artist: song.artistLine), forType: .string)
                            model.say("Lyrics copied")
                            picked = []
                            selecting = false
                        }
                        Chip(text: busy ? "Making the card…" : "Share card", selected: true, small: true) {
                            if !busy { Task { await shareCard() } }
                        }
                    }
                } else {
                    Chip(text: "Select to share", small: true) { selecting = true }
                }
            }
            .padding(.top, 4)
        }
        .onChange(of: lines.count) { _, _ in picked = []; selecting = false }
        .task(id: timed) {
            guard timed else { return }
            while !Task.isCancelled {
                let pos = model.position()
                let c = lines.lastIndex { $0.i("timeMs") >= 0 && Double($0.i("timeMs")) <= pos } ?? -1
                if c != current { current = c }
                try? await Task.sleep(nanoseconds: 200_000_000)
            }
        }
    }
}

/// Sharing lyrics: how many lines can be picked, the plain text, the card and the share sheet.
enum LyricShare {
    static let maxLines = 6

    static func text(_ lines: [String], title: String, artist: String) -> String {
        lines.joined(separator: "\n") + "\n\n— \(title), \(artist)"
    }

    /// The card as a picture, 1080 points wide.
    @MainActor
    static func card(_ lines: [String], title: String, artist: String, cover: NSImage?, tones: [RGB]) -> NSImage? {
        let renderer = ImageRenderer(content: LyricCard(lines: lines, title: title, artist: artist, cover: cover, tones: tones))
        renderer.scale = 1
        return renderer.nsImage
    }

    /// The share sheet with the card and the words.
    @MainActor
    static func present(image: NSImage?, text: String) {
        guard let view = NSApp.keyWindow?.contentView else { return }
        var items: [Any] = []
        if let image { items.append(image) }
        items.append(text)
        let rect = NSRect(x: view.bounds.midX, y: view.bounds.minY + 60, width: 1, height: 1)
        NSSharingServicePicker(items: items).show(relativeTo: rect, of: view, preferredEdge: .minY)
    }
}

/// The lyrics card: the lines large, the song and cover, in the song's colours, with a small Firefin mark.
struct LyricCard: View {
    let lines: [String]
    let title: String
    let artist: String
    let cover: NSImage?
    let tones: [RGB]

    /// A colour pulled towards black so white type reads on it.
    private func deep(_ c: RGB?, _ by: Double, _ fallback: Color) -> Color {
        guard let c else { return fallback }
        return Color(.sRGB, red: c.r * (1 - by), green: c.g * (1 - by), blue: c.b * (1 - by), opacity: 1)
    }

    var body: some View {
        let long = lines.joined().count > 160
        VStack(alignment: .leading, spacing: 50) {
            HStack(spacing: 36) {
                if let cover {
                    Image(nsImage: cover).resizable().aspectRatio(contentMode: .fill)
                        .frame(width: 150, height: 150).clipShape(RoundedRectangle(cornerRadius: 18))
                }
                VStack(alignment: .leading, spacing: 8) {
                    Text(title).font(.system(size: 44, weight: .bold)).lineLimit(1)
                    Text(artist).font(.system(size: 38)).opacity(0.75).lineLimit(1)
                }
                .foregroundStyle(.white)
                Spacer(minLength: 0)
            }
            Text(lines.joined(separator: "\n"))
                .font(.system(size: long ? 58 : 72, weight: .bold))
                .foregroundStyle(.white)
                .lineSpacing(6)
                .frame(maxWidth: .infinity, alignment: .leading)
            Text("Firefin").font(.system(size: 32, weight: .bold)).foregroundStyle(.white.opacity(0.63))
        }
        .padding(90)
        .frame(width: 1080)
        .frame(minHeight: 1080, alignment: .topLeading)
        .background(LinearGradient(colors: [deep(tones.first, 0.45, Color(red: 0.23, green: 0.12, blue: 0.43)),
                                            deep(tones.count > 1 ? tones[1] : tones.first, 0.7, Color(red: 0.1, green: 0.06, blue: 0.19))],
                                   startPoint: .top, endPoint: .bottom))
    }
}
