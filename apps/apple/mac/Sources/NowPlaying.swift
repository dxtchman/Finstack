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

/// Now playing, as the phone lays it out for a wide window: over the cover, large and blurred, the big cover with
/// Sing and the DJ either side (or the lyrics in its place), and beside it the song in its colours, like and dislike,
/// the glass slider, the controls and the radios; the tools along the bottom.
struct NowPlayingPage: View {
    @EnvironmentObject var model: AppModel
    @State private var colors: [Color] = []
    @State private var showLyrics = false
    @State private var lines: [JSON] = []
    @State private var timed = false
    @State private var lyricsSource = ""

    var body: some View {
        let song = model.song
        let main = colors.first ?? G.accent
        GeometryReader { g in
            let side = coverSide(g.size)
            VStack(spacing: 0) {
                NowPlayingTop(main: main)
                if let song {
                    Spacer(minLength: 8)
                    HStack(alignment: .center, spacing: 44) {
                        ZStack {
                            if showLyrics && !lines.isEmpty {
                                LyricsView(lines: lines, timed: timed, source: lyricsSource, accent: main)
                                    .frame(width: side + 120, height: side)
                                    .transition(.opacity)
                            } else {
                                CoverWithSides(song: song, side: side, main: main)
                                    .transition(.opacity)
                            }
                        }
                        .animation(.easeOut(duration: 0.3), value: showLyrics)
                        NowPlayingControls(song: song, colors: colors, lines: lines, timed: timed, showLyrics: $showLyrics)
                            .frame(width: min(480, max(360, g.size.width - side - 260)))
                    }
                    .frame(maxWidth: .infinity)
                    Spacer(minLength: 8)
                    NowPlayingTools(main: main, hasLyrics: !lines.isEmpty, showLyrics: $showLyrics)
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
        .background { NowPlayingBackdrop(cover: song?.image, main: main) }
        .task(id: song?.image) {
            let c = await CoverPalette.colors(song?.image)
            withAnimation(.easeInOut(duration: 0.6)) { colors = c }
        }
        .task(id: song?.id) { await loadLyrics() }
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
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            Image(systemName: icon).font(.system(size: iconSize, weight: .semibold)).foregroundStyle(tint)
                .frame(width: size, height: size)
                .floatingGlass(Circle(), tint: 0.07)
        }
        .buttonStyle(PressStyle())
        .hoverGlow()
        .help(label)
        .accessibilityLabel(label)
    }
}

/// The cover (radius 22) with Sing and the DJ either side of its foot.
struct CoverWithSides: View {
    @EnvironmentObject var model: AppModel
    let song: JSON
    let side: CGFloat
    let main: Color

    var body: some View {
        let singing = model.music["vocals"] != nil && model.music.d("vocals") < 0.999
        let dj = model.music.b("dj")
        HStack(alignment: .bottom, spacing: 12) {
            SideButton(icon: "mic.fill", label: "Sing", on: singing, color: main) {
                Task { _ = try? await Core.shared.obj("music.sing", ["on": !singing]) }
            }
            RemoteImage(url: song.image, placeholder: "music.note")
                .frame(width: side, height: side)
                .clipShape(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
                .shadow(color: .black.opacity(0.5), radius: 26, x: 0, y: 14)
                .id(song.id)
                .transition(.opacity)
            SideButton(icon: "waveform", label: dj ? "DJ on" : "Start DJ", on: dj, color: main) {
                guard let account = model.musicAccount else { return }
                model.command("music.dj", ["accountId": account, "on": !dj])
            }
        }
        .animation(.easeInOut(duration: 0.35), value: song.id)
    }
}

/// Sing and the DJ: an icon in glass over its name.
struct SideButton: View {
    let icon: String
    let label: String
    let on: Bool
    let color: Color
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            VStack(spacing: 4) {
                Image(systemName: icon).font(.system(size: 21, weight: .semibold)).foregroundStyle(on ? color : .white)
                    .frame(width: 50, height: 50)
                    .floatingGlass(Circle(), tint: 0.08)
                Text(label).font(.labelMedium).foregroundStyle(on ? color : .white.opacity(0.75))
            }
            .frame(width: 60)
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
            SeekBar(song: song, main: main).padding(.top, 12)
            Transport(main: main).padding(.top, 6)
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
                FloatingIcon(icon: liked ? "heart.fill" : "heart", tint: liked ? main : .white, label: liked ? "Liked" : "Like") {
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

/// The glass slider with the times under it; LIVE for internet radio.
struct SeekBar: View {
    @EnvironmentObject var model: AppModel
    let song: JSON
    let main: Color
    @State private var dragging: Double?

    var body: some View {
        TimelineView(.periodic(from: .now, by: 0.25)) { _ in
            let pos = model.position()
            if song.b("radio") {
                Text("LIVE  ·  \(clock(Int(pos)))").font(.labelLarge).foregroundStyle(main).padding(.vertical, 12)
            } else {
                let duration = max(1, model.music.d("durationMs"))
                let shown = dragging ?? pos
                VStack(spacing: 2) {
                    GlassSlider(value: min(shown, duration), range: 0...duration, accent: main,
                                onChange: { dragging = $0 },
                                onCommit: { v in
                                    model.command("music.seek", ["positionMs": Int(v)])
                                    dragging = nil
                                })
                    HStack {
                        Text(clock(Int(shown))).font(.labelLarge.monospacedDigit())
                        Spacer()
                        Text("-" + clock(Int(max(0, duration - shown)))).font(.labelLarge.monospacedDigit())
                    }
                    .foregroundStyle(.white.opacity(0.62))
                }
            }
        }
    }
}

/// Shuffle, previous, play/pause in a large white circle, next, and repeat (hold it, or right-click, for the radios).
struct Transport: View {
    @EnvironmentObject var model: AppModel
    let main: Color

    var body: some View {
        let m = model.music
        let shuffle = m.b("shuffle")
        HStack(spacing: 0) {
            TransportButton(icon: "shuffle", size: 22, tint: shuffle ? main : .white.opacity(0.62), label: shuffle ? "Shuffle on" : "Shuffle off") {
                model.command("music.setShuffle", ["on": !shuffle], thenQueue: true)
            }
            Spacer()
            TransportButton(icon: "backward.fill", size: 30, tint: .white, label: "Previous") { model.command("music.previous") }
            Spacer()
            PlayButton()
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
    let action: () -> Void
    @State private var hovering = false

    var body: some View {
        Button(action: action) {
            Image(systemName: icon).font(.system(size: size, weight: .semibold)).foregroundStyle(tint)
                .frame(width: size + 26, height: size + 26)
                .background(Circle().fill(Color.white.opacity(hovering ? 0.08 : 0)))
                .contentShape(Circle())
        }
        .buttonStyle(PressStyle())
        .onHover { hovering = $0 }
        .help(label)
        .accessibilityLabel(label)
    }
}

/// Play and pause: a large lens of glass (white 16 % with the bright edge) and a white icon.
struct PlayButton: View {
    @EnvironmentObject var model: AppModel

    var body: some View {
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
        VStack(spacing: 2) {
            Image(systemName: icon).font(.system(size: 22, weight: .semibold))
                .foregroundStyle(repeatMode != "off" || radioOn ? main : .white.opacity(0.62))
            Text(label).font(.labelSmall).foregroundStyle(.white.opacity(0.62))
        }
        .frame(width: 56, height: 52)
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

    var body: some View {
        let sleep = model.music.o("sleep")
        let speed = model.music["speed"] == nil ? 1 : model.music.d("speed")
        let automix = model.musicSettings.b("automix")
        let sleepLabel = sleep.isEmpty ? "Sleep" : sleep.b("endOfSong") ? "End" : clock(sleep.i("leftMs"))
        HStack(spacing: 0) {
            ToolButton(icon: "quote.bubble", label: "Lyrics", on: showLyrics, color: main, enabled: hasLyrics) { showLyrics.toggle() }
            ToolButton(icon: "slider.vertical.3", label: "EQ", on: false, color: main) { model.open(.settings("music")) }
            ToolButton(icon: "timer", label: sleepLabel, on: !sleep.isEmpty, color: main) {}
                .allowsHitTesting(false)
                .overlay { Color.clear.contentShape(Rectangle()).opensMenu { sleepMenu(on: !sleep.isEmpty) } }
            ToolButton(icon: "speedometer", label: abs(speed - 1) > 0.001 ? String(format: "%.2g×", speed) : "Speed",
                       on: abs(speed - 1) > 0.001, color: main) {}
                .allowsHitTesting(false)
                .overlay { Color.clear.contentShape(Rectangle()).opensMenu { speedMenu(speed) } }
            ToolButton(icon: "infinity", label: "Automix", on: automix, color: main) { model.setMusicSetting("automix", !automix) }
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

/// One of the tools: an icon over its name, in the song's colour when on.
struct ToolButton: View {
    let icon: String
    let label: String
    let on: Bool
    let color: Color
    var enabled = true
    let action: () -> Void
    @State private var hovering = false

    var body: some View {
        let tint: Color = !enabled ? .white.opacity(0.3) : on ? color : .white.opacity(0.82)
        Button(action: action) {
            VStack(spacing: 3) {
                Image(systemName: icon).font(.system(size: 20, weight: .medium))
                    .frame(height: 24)
                Text(label).font(.labelMedium).lineLimit(1)
            }
            .foregroundStyle(tint)
            .frame(maxWidth: .infinity)
            .padding(.vertical, 6)
            .background(RoundedRectangle(cornerRadius: 14, style: .continuous).fill(Color.white.opacity(hovering && enabled ? 0.08 : 0)))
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
    @State private var current = -1

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            ScrollViewReader { proxy in
                ScrollView(.vertical, showsIndicators: false) {
                    LazyVStack(alignment: .leading, spacing: 0) {
                        ForEach(Array(lines.enumerated()), id: \.offset) { i, line in
                            let now = i == current
                            let past = timed && i < current
                            Text(line.s("text").isEmpty ? "♪" : line.s("text"))
                                .font(.system(size: timed ? 26 : 18, weight: now ? .bold : .semibold))
                                .foregroundStyle(now ? accent : past ? Color.white.opacity(0.55) : timed ? Color.white.opacity(0.35) : Color.white)
                                .frame(maxWidth: .infinity, alignment: .leading)
                                .padding(.vertical, timed ? 8 : 3)
                                .contentShape(Rectangle())
                                .onTapGesture {
                                    if timed && line.i("timeMs") >= 0 { model.command("music.seek", ["positionMs": line.i("timeMs")]) }
                                }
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
            if source == "lrclib" || source == "server" {
                Text(source == "lrclib" ? "Lyrics from LRCLIB" : "Lyrics from your server").font(.labelSmall).foregroundStyle(G.dim)
                    .padding(.top, 4)
            }
        }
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
