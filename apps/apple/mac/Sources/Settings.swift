import AppKit
import SwiftUI

// A tab's own settings (the gear by Refresh: Media's playback, Music's sound, the DJ's voice and the library) and
// the Profile tab (servers, the look). The core keeps and applies the settings (video.settings.*, music.settings.*);
// these only show and change them.

/// Languages to choose from, as servers name them (ISO 639-2).
private let languages: [(String, String)] = [
    ("eng", "English"), ("spa", "Spanish"), ("fre", "French"), ("ger", "German"), ("ita", "Italian"), ("por", "Portuguese"),
    ("dut", "Dutch"), ("swe", "Swedish"), ("nor", "Norwegian"), ("dan", "Danish"), ("fin", "Finnish"), ("pol", "Polish"),
    ("rus", "Russian"), ("jpn", "Japanese"), ("kor", "Korean"), ("chi", "Chinese"), ("hin", "Hindi"), ("ara", "Arabic"),
    ("tur", "Turkish"), ("gre", "Greek"),
]

private let bitrates: [(String, String)] = [
    ("0", "No limit"), ("120000000", "120 Mbps"), ("80000000", "80 Mbps"), ("40000000", "40 Mbps"), ("20000000", "20 Mbps"),
    ("10000000", "10 Mbps"), ("8000000", "8 Mbps"), ("4000000", "4 Mbps"), ("2000000", "2 Mbps"), ("1000000", "1 Mbps"),
]

/// Stream qualities: the file as it is, or converted down to this many kbit/s.
private let qualities: [(String, String)] = [("0", "Original file"), ("320", "320 kbit/s"), ("256", "256 kbit/s"),
                                             ("192", "192 kbit/s"), ("128", "128 kbit/s"), ("96", "96 kbit/s")]

private let moods: [(String, String)] = [("normal", "Normal"), ("hype", "Hype"), ("chill", "Chill"), ("sassy", "Sassy"),
                                         ("angry", "Angry"), ("sad", "Sad"), ("funny", "Funny")]

/// A tab's settings page: "Media Settings" or "Music Settings".
struct TabSettingsPage: View {
    @EnvironmentObject var model: AppModel
    let kind: String

    var body: some View {
        VStack(spacing: 0) {
            SettingsHeader(title: kind == "media" ? "Media Settings" : "Music Settings") { model.back() }
            PageScroll {
                VStack(alignment: .leading, spacing: 12) {
                    if kind == "media" {
                        SectionTitle("Playback")
                        PlaybackSettings()
                    } else if model.musicAccount != nil {
                        SectionTitle("Playback and sound")
                        SoundSettings()
                        SectionTitle("Music library")
                        MusicLibrarySettings()
                    } else {
                        Text("There's no music library on your servers.").font(.bodyMedium).foregroundStyle(G.dim)
                    }
                    BottomRoom(tabs: false)
                }
                .frame(maxWidth: 760, alignment: .leading)
                .padding(.horizontal, 20).padding(.top, 4)
            }
        }
    }
}

// ---------------------------------------------------------------- the pieces

struct SectionTitle: View {
    let text: String

    init(_ text: String) {
        self.text = text
    }

    var body: some View {
        Text(text).font(.titleMedium).foregroundStyle(G.text).padding(.top, 12)
    }
}

/// Settings in a card of glass.
struct SettingsCard<Content: View>: View {
    @ViewBuilder let content: () -> Content

    var body: some View {
        VStack(alignment: .leading, spacing: 2) { content() }
            .padding(.horizontal, 16).padding(.vertical, 8)
            .frame(maxWidth: .infinity, alignment: .leading)
            .glassCard(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
    }
}

/// A choice: its name (and a line about it), the current one on the right; click for a glass menu of them.
struct SettingChoice: View {
    let title: String
    let value: String
    let options: [(String, String)]
    var detail: String?
    let pick: (String) -> Void
    @State private var hovering = false

    var body: some View {
        VStack(spacing: 0) {
            HStack(spacing: 12) {
                VStack(alignment: .leading, spacing: 2) {
                    Text(title).font(.bodyLarge).foregroundStyle(G.text)
                    if let detail { Text(detail).font(.bodySmall).foregroundStyle(G.dim) }
                }
                Spacer()
                HStack(spacing: 4) {
                    Text(options.first { $0.0 == value }?.1 ?? value).font(.bodyMedium).foregroundStyle(G.accent)
                    Image(systemName: "chevron.up.chevron.down").font(.system(size: 10, weight: .semibold)).foregroundStyle(G.dim)
                }
            }
            .padding(.vertical, 10)
            .background(RoundedRectangle(cornerRadius: 10, style: .continuous).fill(Color.white.opacity(hovering ? 0.04 : 0)).padding(.horizontal, -8))
            .onHover { hovering = $0 }
            .opensMenu {
                options.map { o in MenuEntry(o.1, nil, chosen: o.0 == value) { if o.0 != value { pick(o.0) } } }
            }
            Divider().overlay(G.dim.opacity(0.12))
        }
    }
}

/// A switch with its name and a line about it.
struct SettingSwitch: View {
    let title: String
    var detail: String?
    let on: Bool
    let change: (Bool) -> Void

    var body: some View {
        HStack(spacing: 12) {
            VStack(alignment: .leading, spacing: 2) {
                Text(title).font(.bodyLarge).foregroundStyle(G.text)
                if let detail { Text(detail).font(.bodySmall).foregroundStyle(G.dim).fixedSize(horizontal: false, vertical: true) }
            }
            Spacer()
            GlassToggle(on: on, change: change)
        }
        .padding(.vertical, 8)
        .contentShape(Rectangle())
        .onTapGesture { change(!on) }
    }
}

/// A slider that moves freely and tells the core only when it's let go.
struct SettingSlider: View {
    let title: String
    let value: Double
    let range: ClosedRange<Double>
    var step: Double = 0
    let label: (Double) -> String
    let done: (Double) -> Void
    @State private var moving: Double?

    var body: some View {
        let shown = moving ?? value
        VStack(spacing: 2) {
            HStack {
                Text(title).font(.bodyLarge).foregroundStyle(G.text)
                Spacer()
                Text(label(shown)).font(.bodyMedium.monospacedDigit()).foregroundStyle(G.accent)
            }
            GlassSlider(value: min(max(shown, range.lowerBound), range.upperBound), range: range, step: step,
                        onChange: { moving = $0 },
                        onCommit: { v in
                            moving = nil
                            done(v)
                        })
        }
        .padding(.top, 6)
    }
}

func decibels(_ v: Double) -> String {
    if v > 0.05 { return String(format: "+%.1f dB", v) }
    if v < -0.05 { return String(format: "%.1f dB", v) }
    return "0 dB"
}

// ---------------------------------------------------------------- films and shows

struct PlaybackSettings: View {
    @EnvironmentObject var model: AppModel

    var body: some View {
        let s = model.videoSettings
        SettingsCard {
            SettingChoice(title: "Streaming quality", value: String(s.i("maxBitrate")), options: bitrates,
                          detail: "The most a film may use; above this the server converts it") {
                model.setVideoSetting("maxBitrate", Int($0) ?? 0)
            }
            SettingChoice(title: "Audio language", value: s.s("audioLanguage"), options: [("", "The file's default")] + languages) {
                model.setVideoSetting("audioLanguage", $0)
            }
            SettingChoice(title: "Subtitles", value: s.s("subtitleMode").isEmpty ? "default" : s.s("subtitleMode"),
                          options: [("default", "As the server suggests"), ("always", "Always"), ("forced", "Only signs and foreign lines"), ("off", "Off")]) {
                model.setVideoSetting("subtitleMode", $0)
            }
            if s.s("subtitleMode") == "always" {
                SettingChoice(title: "Subtitle language", value: s.s("subtitleLanguage"), options: [("", "The audio's language")] + languages) {
                    model.setVideoSetting("subtitleLanguage", $0)
                }
            }
            SettingSlider(title: "Subtitle size", value: s["subtitleScale"] == nil ? 1 : s.d("subtitleScale"), range: 0.5...3, step: 0.1,
                          label: { String(format: "%.1f×", $0) }) { model.setVideoSetting("subtitleScale", $0) }
            SettingChoice(title: "Intros and recaps", value: s.s("skipIntro").isEmpty ? "ask" : s.s("skipIntro"),
                          options: [("ask", "Show a Skip button"), ("auto", "Skip them"), ("off", "Play them")]) {
                model.setVideoSetting("skipIntro", $0)
            }
            SettingSwitch(title: "Play the next episode", detail: "Counts down at the end of an episode",
                          on: s["autoplayNext"] == nil ? true : s.b("autoplayNext")) { model.setVideoSetting("autoplayNext", $0) }
            SettingSwitch(title: "Hardware decoding", detail: "Turn off if a video shows wrong colours or blocks",
                          on: s["hardwareDecoding"] == nil ? true : s.b("hardwareDecoding")) { model.setVideoSetting("hardwareDecoding", $0) }
        }
    }
}

// ---------------------------------------------------------------- music

struct SoundSettings: View {
    @EnvironmentObject var model: AppModel

    var body: some View {
        let s = model.musicSettings
        let sound = s.o("sound")
        VStack(spacing: 12) {
            SettingsCard {
                SettingSlider(title: "Crossfade", value: s.d("crossfadeSec"), range: 0...12, step: 1,
                              label: { Int($0) == 0 ? "Gapless" : "\(Int($0)) s" }) { model.setMusicSetting("crossfadeSec", Int($0)) }
                AutomixRows()
                SettingSwitch(title: "Volume leveling", detail: "Plays every song at the same loudness",
                              on: s.s("leveling") != "off") { model.setMusicSetting("leveling", $0 ? "track" : "off") }
            }
            DjVoiceCard()
            SettingsCard {
                SettingChoice(title: "Stream quality", value: String(s.i("streamKbps")), options: qualities) {
                    model.setMusicSetting("streamKbps", Int($0) ?? 0)
                }
                SettingSwitch(title: "Skip silence", detail: "Leaves out long quiet stretches, such as a song's silent ending",
                              on: s.b("skipSilence")) { model.setMusicSetting("skipSilence", $0) }
                SettingSwitch(title: "Lyrics from LRCLIB", detail: "When your server has none for a song",
                              on: s["onlineLyrics"] == nil ? true : s.b("onlineLyrics")) { model.setMusicSetting("onlineLyrics", $0) }
            }
            // Now playing.
            SettingsCard {
                SettingSwitch(title: "Keep the screen on", detail: "While Now playing shows and music plays, the Mac doesn't sleep or dim the screen",
                              on: s["keepScreenOn"] == nil ? true : s.b("keepScreenOn")) { model.setMusicSetting("keepScreenOn", $0) }
                SettingSwitch(title: "Visualizer", detail: "Bars round the cover and waves round the play button, moving with the music (or right-click the cover)",
                              on: s["vizPulse"] == nil ? true : s.b("vizPulse")) { model.setMusicSetting("vizPulse", $0) }
                SettingSwitch(title: "Spinning record", detail: "The song as a record that turns while it plays (or click the cover)",
                              on: s["discArt"] == nil ? true : s.b("discArt")) { model.setMusicSetting("discArt", $0) }
            }
            EqCard()
            SettingsCard {
                SettingSlider(title: "Balance", value: sound.d("balance"), range: -1...1, step: 0.1, label: { v in
                    v < -0.01 ? "L \(Int((-v * 100).rounded()))%" : v > 0.01 ? "R \(Int((v * 100).rounded()))%" : "Centre"
                }) { model.setSound("balance", $0) }
                SettingSlider(title: "Stereo width", value: sound["width"] == nil ? 1 : sound.d("width"), range: 0...2, step: 0.1, label: { v in
                    v >= 0.95 && v <= 1.05 ? "As recorded" : "\(Int((v * 100).rounded()))%"
                }) { model.setSound("width", $0) }
                SettingSwitch(title: "Mono", detail: "Both ears hear everything", on: sound.b("mono")) { model.setSound("mono", $0) }
                SettingSwitch(title: "Crossfeed", detail: "Softens hard left/right stereo on headphones", on: sound.b("crossfeed")) {
                    model.setSound("crossfeed", $0)
                }
            }
        }
    }
}

/// The equalizer: on or off, its curve, presets, Flat, the preamp and each band.
struct EqCard: View {
    @EnvironmentObject var model: AppModel
    @State private var labels: [String] = []
    @State private var curve: [Double] = []
    @State private var guardDb = 0.0
    @State private var presets: [JSON] = []

    var body: some View {
        let sound = model.musicSettings.o("sound")
        let eq = sound.o("eq")
        let bands = (eq["bands"] as? [NSNumber])?.map { $0.doubleValue } ?? Array(repeating: 0, count: 10)
        let on = eq.b("on")
        SettingsCard {
            SettingSwitch(title: "Equalizer", detail: nil, on: on) { model.setEq("on", $0) }
            if curve.count > 1 {
                EqCurve(db: curve).frame(height: 90).padding(.vertical, 6)
                if guardDb < -0.05 {
                    Text(String(format: "Prevent clipping turns it down %.1f dB", -guardDb)).font(.bodySmall).foregroundStyle(G.dim)
                }
            }
            if on {
                HStack(spacing: 8) {
                    PillLabel(text: "Presets", on: false, menu: true).opensMenu(fromLeft: true) { presetsMenu(bands.count) }
                    GlassPill(text: "Flat", height: 32) {
                        var flat = eq
                        flat["preamp"] = 0
                        flat["bass"] = 0
                        flat["treble"] = 0
                        flat["bands"] = Array(repeating: 0, count: bands.count)
                        model.setSound("eq", flat)
                    }
                }
                .padding(.vertical, 6)
                SettingSlider(title: "Preamp", value: eq.d("preamp"), range: -12...12, step: 0.5, label: decibels) { model.setEq("preamp", $0) }
                ForEach(0..<bands.count, id: \.self) { i in
                    SettingSlider(title: i < labels.count ? "\(labels[i]) Hz" : "Band \(i + 1)", value: bands[i], range: -12...12, step: 0.5,
                                  label: decibels) { v in
                        var next = bands
                        next[i] = v
                        model.setEq("bands", next)
                    }
                }
            }
        }
        .task(id: bands.count) {
            let r = try? await Core.shared.obj("music.eq.layout", ["bands": bands.count])
            labels = r?["labels"] as? [String] ?? []
            if presets.isEmpty { presets = (try? await Core.shared.obj("music.eq.presets"))?.a("presets") ?? [] }
        }
        .task(id: "\(sound)") {
            try? await Task.sleep(nanoseconds: 120_000_000)
            guard !Task.isCancelled else { return }
            let r = try? await Core.shared.obj("music.eq.curve", ["sound": sound])
            curve = (r?["db"] as? [NSNumber])?.map { $0.doubleValue } ?? []
            guardDb = r?.d("guardDb") ?? 0
        }
    }

    /// The built-in presets, then yours; picking one sets the bands (stretched to the layout in use).
    private func presetsMenu(_ count: Int) -> [MenuEntry] {
        if presets.isEmpty { return [MenuEntry("No presets", nil) {}] }
        return presets.map { p in
            MenuEntry(p.s("name"), nil) {
                Task {
                    do {
                        let r = try await Core.shared.obj("music.eq.preset", ["name": p.s("name"), "bands": count])
                        let values = (r["bands"] as? [NSNumber])?.map { $0.doubleValue } ?? []
                        if !values.isEmpty { model.setEq("bands", values) }
                    } catch { model.say(error.localizedDescription) }
                }
            }
        }
    }
}

/// The whole sound's curve from 20 Hz to 20 kHz, −12 to +12 dB.
struct EqCurve: View {
    let db: [Double]

    var body: some View {
        GeometryReader { g in
            let w = g.size.width, h = g.size.height
            ZStack {
                Path { p in
                    p.move(to: CGPoint(x: 0, y: h / 2))
                    p.addLine(to: CGPoint(x: w, y: h / 2))
                }
                .stroke(G.dim.opacity(0.25), style: StrokeStyle(lineWidth: 1, dash: [3, 3]))
                Path { p in
                    for (i, v) in db.enumerated() {
                        let x = w * CGFloat(i) / CGFloat(max(1, db.count - 1))
                        let y = h / 2 - CGFloat(max(-12, min(12, v)) / 12) * (h / 2 - 4)
                        if i == 0 { p.move(to: CGPoint(x: x, y: y)) } else { p.addLine(to: CGPoint(x: x, y: y)) }
                    }
                }
                .stroke(G.accent, style: StrokeStyle(lineWidth: 2, lineCap: .round, lineJoin: .round))
            }
        }
    }
}

/// How the music library copy on this Mac stands, and copying it again.
struct MusicLibrarySettings: View {
    @EnvironmentObject var model: AppModel

    var body: some View {
        let status = model.musicStatus
        let synced = status.a("libraries").map { $0.d("syncedAt") }.max() ?? 0
        SettingsCard {
            VStack(alignment: .leading, spacing: 4) {
                Text(synced > 0 ? "\(grouped(status.i("songs"))) songs, \(grouped(status.i("albums"))) albums, \(grouped(status.i("artists"))) artists on this Mac"
                     : "Not copied to this Mac yet").font(.bodyMedium).foregroundStyle(G.text)
                if synced > 0 {
                    Text("Last copied " + Date(timeIntervalSince1970: synced).formatted(date: .abbreviated, time: .shortened))
                        .font(.bodySmall).foregroundStyle(G.dim)
                }
                if model.syncing {
                    HStack(spacing: 10) {
                        ProgressView().controlSize(.small).tint(G.accent)
                        Text(model.syncTotal > 0 ? "Copying: \(grouped(model.syncDone)) of \(grouped(model.syncTotal))" : "Copying…")
                            .font(.bodySmall).foregroundStyle(G.dim)
                    }
                    .padding(.top, 8)
                } else {
                    GlassPill(text: "Copy the whole library again", icon: "arrow.clockwise", height: 34) {
                        Task { await model.syncMusic(full: true) }
                    }
                    .padding(.top, 8)
                }
            }
            .padding(.vertical, 8)
        }
        .task { await model.loadMusicStatus() }
    }
}

// ---------------------------------------------------------------- Profile

/// The Profile tab: the servers and accounts, the themes (Glass in use, with the backdrop picked live), your name,
/// and what this is.
struct ProfileTab: View {
    @EnvironmentObject var model: AppModel
    @State private var name = ""

    var body: some View {
        PageScroll {
            VStack(alignment: .leading, spacing: 12) {
                SectionTitle("Servers")
                ForEach(Array(model.accounts.enumerated()), id: \.offset) { _, a in
                    AccountCard(account: a)
                }
                WhitePill(text: "Add a server", icon: "plus") { model.addingServer = true }

                SectionTitle("Theme")
                ThemeList()
                // Glass tiles straight on the page, so the backdrop in use shows through them.
                Text("Backdrop").font(.bodyLarge).foregroundStyle(G.text).padding(.top, 6)
                BackdropPicker()

                SectionTitle("You")
                SettingsCard {
                    VStack(alignment: .leading, spacing: 6) {
                        Text("What Firefin calls you").font(.bodyLarge).foregroundStyle(G.text)
                        Text("The DJ and the other smart features use it.").font(.bodySmall).foregroundStyle(G.dim)
                        GlassField(text: $name, placeholder: "Your name")
                            .onSubmit(saveName)
                            .padding(.top, 4)
                    }
                    .padding(.vertical, 8)
                }

                Text("Settings for films and shows, and for music, are on the Media and Music tabs (the gear by Refresh).")
                    .font(.bodySmall).foregroundStyle(G.dim)

                SectionTitle("About")
                Text(aboutText).font(.bodySmall).foregroundStyle(G.dim)
                WhitePill(text: "Check for updates", icon: "arrow.down.circle") {
                    if let url = URL(string: "https://github.com/dxtchman/Firefin/releases/tag/android-preview") {
                        NSWorkspace.shared.open(url)
                    }
                }
                BottomRoom()
            }
            .frame(maxWidth: 760, alignment: .leading)
            .padding(.horizontal, 20).padding(.top, 4)
        }
        .onAppear {
            name = Core.shared.callNow("settings.get", ["key": "profile.name", "default": ""]) as? String ?? ""
        }
        .onDisappear(perform: saveName)
    }

    private func saveName() {
        _ = Core.shared.callNow("settings.set", ["key": "profile.name", "value": name.trimmingCharacters(in: .whitespaces)])
    }

    private var aboutText: String {
        let version = Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String ?? model.about.s("version")
        var t = "Firefin \(version)"
        if !model.about.isEmpty {
            t += "\n\(model.about.s("audioEngine"))  ·  SQLite \(model.about.s("sqlite"))"
            t += "\nThis device: \(model.about.s("deviceName"))"
        }
        return t
    }
}

/// A server and who's signed in to it, with Sign out.
struct AccountCard: View {
    @EnvironmentObject var model: AppModel
    let account: JSON

    var body: some View {
        let server = account.o("server")
        HStack(spacing: 14) {
            Image(systemName: "server.rack").font(.system(size: 20)).foregroundStyle(G.accent).frame(width: 28)
            VStack(alignment: .leading, spacing: 2) {
                Text(server.s("name")).font(.titleMedium).foregroundStyle(G.text)
                Text("\(account.s("userName"))  ·  \(server.s("kindName")) \(server.s("version"))").font(.bodySmall).foregroundStyle(G.dim)
                Text(server.s("url")).font(.bodySmall).foregroundStyle(G.dim).lineLimit(1).truncationMode(.middle)
            }
            Spacer()
            GlassCircleButton(icon: "rectangle.portrait.and.arrow.right", label: "Sign out") {
                let id = account.id
                let name = server.s("name")
                model.dialog = Dialog(kind: .confirm(title: "Sign out of \(name)?",
                                                     text: "Firefin forgets this server's sign-in and its saved libraries on this Mac.",
                                                     button: "Sign out", action: { Task { await model.signOut(id) } }))
            }
        }
        .padding(16)
        .glassCard(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
    }
}

/// The themes the core has, each with a tiny preview of its colours; Glass is the one in use (the Mac draws Glass).
struct ThemeList: View {
    @EnvironmentObject var model: AppModel
    @State private var themes: [JSON] = []

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            if themes.isEmpty {
                ThemeRow(theme: ["id": "glass", "name": "Glass", "tagline": model.glassTagline], selected: true)
            } else {
                ForEach(Array(themes.enumerated()), id: \.offset) { _, t in
                    ThemeRow(theme: t, selected: t.id == "glass")
                }
                Text("The Mac app draws the Glass look; the others are on the phone for now.")
                    .font(.bodySmall).foregroundStyle(G.dim)
            }
        }
        .task {
            guard themes.isEmpty, let list = try? await Core.shared.call("themes.list") as? [JSON] else { return }
            var full: [JSON] = []
            for t in list {
                var doc = (try? await Core.shared.obj("themes.get", ["id": t.id])) ?? [:]
                if doc.s("name").isEmpty { doc["name"] = t.s("name") }
                if doc.s("tagline").isEmpty { doc["tagline"] = t.s("tagline") }
                doc["id"] = t.id
                full.append(doc)
            }
            themes = full
        }
    }
}

/// A theme: a tiny preview (its background, a card and its accent), its name and line, "In use" when it is.
struct ThemeRow: View {
    @EnvironmentObject var model: AppModel
    let theme: JSON
    let selected: Bool

    var body: some View {
        let shape = RoundedRectangle(cornerRadius: 14, style: .continuous)
        HStack(spacing: 14) {
            ThemePreview(theme: theme)
            VStack(alignment: .leading, spacing: 2) {
                Text(theme.s("name")).font(.titleSmall).foregroundStyle(G.text)
                Text(theme.s("tagline")).font(.bodySmall).foregroundStyle(G.dim)
            }
            Spacer()
            if selected { Text("In use").font(.labelSmall).foregroundStyle(G.accent) }
        }
        .padding(12)
        .background(shape.fill(G.surface))
        .overlay(shape.strokeBorder(selected ? G.accent : Color.clear, lineWidth: 2))
    }
}

struct ThemePreview: View {
    @EnvironmentObject var model: AppModel
    let theme: JSON

    var body: some View {
        let colors = theme.o("colors")
        let glass = theme.o("effects").b("glass")
        let radius = min(6, max(0, theme.o("shape").d("cardRadius")))
        let accent = (theme.o("gradients").o("accent")["colors"] as? [String] ?? []).map { Color(hex: $0) }
        ZStack(alignment: .topLeading) {
            if glass {
                Wash(choice: model.backdrop == "nowplaying" ? "jellyfin" : model.backdrop, width: 64)
            } else {
                LinearGradient(colors: background(theme), startPoint: .top, endPoint: .bottom)
            }
            RoundedRectangle(cornerRadius: radius, style: .continuous)
                .fill(glass ? Color.white.opacity(0.12) : Color(hex: colors.s("surfaceHigh").isEmpty ? "#2A2A2A" : colors.s("surfaceHigh")))
                .frame(width: 30, height: 18).padding(6)
            Circle()
                .fill(LinearGradient(colors: accent.count >= 2 ? accent : [Color(hex: accentHex(colors)), Color(hex: accentHex(colors))],
                                     startPoint: .leading, endPoint: .trailing))
                .frame(width: 14, height: 14)
                .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .bottomTrailing).padding(6)
        }
        .frame(width: 64, height: 44)
        .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
    }

    private func accentHex(_ colors: JSON) -> String {
        colors.s("accent").isEmpty ? "#E23B3B" : colors.s("accent")
    }

    /// The theme's background gradient, or its flat background.
    private func background(_ t: JSON) -> [Color] {
        let list = (t.o("gradients").o("background")["colors"] as? [String] ?? []).map { Color(hex: $0) }
        if list.count >= 2 { return list }
        let flat = Color(hex: t.o("colors").s("background").isEmpty ? "#0B0B0B" : t.o("colors").s("background"))
        return [flat, flat]
    }
}

/// The six backdrops as glass tiles, each with a small live preview; the chosen one is the brighter lens with a tick.
/// Picking one shows it at once.
struct BackdropPicker: View {
    @EnvironmentObject var model: AppModel

    var body: some View {
        LazyVGrid(columns: [GridItem(.adaptive(minimum: 116), spacing: 12)], spacing: 12) {
            ForEach(Backdrops.all.indices, id: \.self) { i in
                let b = Backdrops.all[i]
                BackdropTile(id: b.id, name: b.name, chosen: model.backdrop == b.id) {
                    withAnimation(.easeInOut(duration: 0.4)) { model.backdrop = b.id }
                }
            }
        }
    }
}

struct BackdropTile: View {
    @EnvironmentObject var model: AppModel
    let id: String
    let name: String
    let chosen: Bool
    let action: () -> Void

    var body: some View {
        let tile = RoundedRectangle(cornerRadius: 18, style: .continuous)
        let inner = RoundedRectangle(cornerRadius: 12, style: .continuous)
        Button(action: action) {
            VStack(spacing: 7) {
                ZStack {
                    Color(hex: "#06060B")
                    if id == "nowplaying" {
                        if let cover = model.song?.image {
                            GeometryReader { g in CoverWash(url: cover, size: g.size, scale: 1.6, blur: 14) }
                            Color.black.opacity(0.45)
                        } else {
                            Wash(choice: "jellyfin", width: 104)
                            Image(systemName: "music.note").font(.system(size: 18)).foregroundStyle(G.dim)
                        }
                    } else {
                        Wash(choice: id, width: 104)
                    }
                }
                .frame(height: 62)
                .clipShape(inner)
                .overlay(GlassEdge(shape: inner, strength: 0.6))
                HStack(spacing: 4) {
                    if chosen { Image(systemName: "checkmark").font(.system(size: 11, weight: .bold)) }
                    Text(name).font(.labelMedium).fontWeight(chosen ? .semibold : nil).lineLimit(1)
                }
                .foregroundStyle(chosen ? G.text : G.dim)
            }
            .padding(7)
            .modifier(BackdropTileGlass(chosen: chosen, shape: tile))
            .hoverLift(1.03)
        }
        .buttonStyle(PressStyle(scale: 0.96))
        .animation(.easeOut(duration: 0.2), value: chosen)
        .help(name)
        .accessibilityLabel(chosen ? "\(name), in use" : name)
    }
}

/// A backdrop tile's glass: the lens when it's the chosen one, a glass card otherwise.
struct BackdropTileGlass<S: InsettableShape>: ViewModifier {
    let chosen: Bool
    let shape: S

    @ViewBuilder
    func body(content: Content) -> some View {
        if chosen {
            content.glassLens(shape)
        } else {
            content.glassCard(shape)
        }
    }
}

/// The DJ's voice: this Mac's own, or a natural one made on your PC (the companion behind your server); and the
/// DJ's mood. Picking one plays a sample.
/// Automix, as the phone has it: which rows show, their words and their choices come from the core (music.automix),
/// asked again whenever the settings change.
struct AutomixRows: View {
    @EnvironmentObject var model: AppModel
    @State private var rows: [JSON] = []

    var body: some View {
        let s = model.musicSettings
        VStack(alignment: .leading, spacing: 2) {
            ForEach(Array(rows.enumerated()), id: \.offset) { _, row in
                let key = row.s("setting")
                let now = s[key] ?? row["value"]
                if row.s("kind") == "switch" {
                    SettingSwitch(title: row.s("title"), detail: row.s("detail").isEmpty ? nil : row.s("detail"),
                                  on: (now as? NSNumber)?.boolValue ?? false) { model.setMusicSetting(key, $0) }
                } else {
                    let options = row.a("options")
                    SettingChoice(title: row.s("title"), value: Self.text(now),
                                  options: options.map { (Self.text($0["value"]), $0.s("title")) }) { picked in
                        if let v = options.first(where: { Self.text($0["value"]) == picked })?["value"] { model.setMusicSetting(key, v) }
                    }
                    if !row.s("note").isEmpty {
                        Text(row.s("note")).font(.bodySmall).foregroundStyle(G.dim)
                            .fixedSize(horizontal: false, vertical: true).padding(.bottom, 8)
                    }
                }
            }
        }
        .task(id: Self.watched.map { "\(s[$0] ?? "")" }.joined(separator: "|")) {
            if let r = try? await Core.shared.obj("music.automix") { rows = r.a("rows") }
        }
    }

    /// The settings that change which rows show and what they say.
    private static let watched = ["automix", "automixStyle", "automixBeats", "automixOrder", "automixStretch", "crossfadeSameAlbum", "crossfadeSec"]

    /// A choice's value as the menu compares it ("mix", "16").
    private static func text(_ v: Any?) -> String {
        if let n = v as? NSNumber { return String(n.intValue) }
        return v as? String ?? ""
    }
}

struct DjVoiceCard: View {
    @EnvironmentObject var model: AppModel
    @State private var voices: [JSON]?
    @State private var status = ""
    @State private var busy: String?
    @State private var ahead: Task<Void, Never>?

    var body: some View {
        let chosen = model.musicSettings.s("djVoice")
        let mood = model.musicSettings.s("djMood").isEmpty ? "normal" : model.musicSettings.s("djMood")
        SettingsCard {
            VStack(alignment: .leading, spacing: 4) {
                Text("DJ voice").font(.titleSmall).foregroundStyle(G.text).padding(.top, 8)
                Text("This Mac's voice, or a natural one made on your PC. Click a PC voice to hear it.")
                    .font(.bodySmall).foregroundStyle(G.dim)
                VoiceRow(name: "This Mac's voice", selected: chosen.isEmpty, busy: false) { pick("", name: "your DJ") }
                // A voice the PC used to have stays shown as the choice, and says so, rather than another standing in.
                if !chosen.isEmpty, let list = voices, !list.isEmpty, !list.contains(where: { $0.id == chosen }) {
                    VoiceRow(name: chosen.prefix(1).uppercased() + chosen.dropFirst() + " (not on your PC any more: pick another)",
                             selected: true, busy: false) {}
                }
                ForEach(Array((voices ?? []).enumerated()), id: \.offset) { _, v in
                    VoiceRow(name: v.s("name"), selected: chosen == v.id, busy: busy == v.id) { pick(v.id, name: v.s("name")) }
                }
                if !status.isEmpty {
                    Text(status).font(.bodySmall).foregroundStyle(G.dim).padding(.vertical, 4)
                }
                Text("DJ mood").font(.titleSmall).foregroundStyle(G.text).padding(.top, 10)
                ScrollView(.horizontal, showsIndicators: false) {
                    HStack(spacing: 8) {
                        ForEach(moods.indices, id: \.self) { i in
                            Chip(text: moods[i].1, selected: mood == moods[i].0, small: true) { chooseMood(moods[i].0, voice: chosen) }
                        }
                    }
                    .padding(.vertical, 2)
                }
                .padding(.bottom, 10)
            }
        }
        .task {
            guard voices == nil, let account = model.musicAccount else { return }
            // The PC loads its voice now; last time's list shows at once and the PC's answer replaces it.
            Task { _ = try? await Core.shared.obj("music.dj.warm", ["accountId": account]) }
            if let kept = try? await Core.shared.obj("music.dj.voices", ["accountId": account, "cached": true]).a("voices"),
               !kept.isEmpty {
                voices = kept
            } else {
                status = "Checking your PC…"
            }
            do {
                voices = try await Core.shared.obj("music.dj.voices", ["accountId": account]).a("voices")
                status = ""
            } catch {
                if voices?.isEmpty ?? true { voices = [] }
                status = error.localizedDescription
            }
            fetchAhead(mood: currentMood, chosen: model.musicSettings.s("djVoice"))
        }
        .onDisappear { ahead?.cancel() }
    }

    private var currentMood: String {
        model.musicSettings.s("djMood").isEmpty ? "normal" : model.musicSettings.s("djMood")
    }

    /// Samples fetched ahead, one at a time: the mood showing for every voice, then every mood of the chosen voice.
    /// Sidecar makes them all ahead and the core keeps each one it fetched, so a click plays straight away.
    private func fetchAhead(mood: String, chosen: String) {
        guard let account = model.musicAccount, let list = voices, !list.isEmpty else { return }
        var wanted: [(String, String, String)] = []
        for v in list.filter({ $0.id == chosen }) + list.filter({ $0.id != chosen }) { wanted.append((v.id, v.s("name"), mood)) }
        if let c = list.first(where: { $0.id == chosen }) {
            for m in moods where m.0 != mood { wanted.append((c.id, c.s("name"), m.0)) }
        }
        ahead?.cancel()
        ahead = Task {
            for (id, name, m) in wanted {
                if Task.isCancelled { return }
                do {
                    _ = try await Core.shared.obj("music.dj.sample", ["accountId": account, "voice": id, "name": name, "mood": m])
                } catch {
                    return  // the PC isn't answering: no point asking for the rest
                }
            }
        }
    }

    private func pick(_ id: String, name: String) {
        guard let account = model.musicAccount else { return }
        model.setMusicSetting("djVoice", id)
        guard !id.isEmpty else { return }
        busy = id
        let mood = currentMood
        // Samples are on this Mac or made ahead on the PC, so they play at once; say so only when one isn't.
        let slow = Task {
            try? await Task.sleep(nanoseconds: 1_500_000_000)
            if !Task.isCancelled { status = "Making a sample on your PC…" }
        }
        Task {
            do {
                let r = try await Core.shared.obj("music.dj.sample", ["accountId": account, "voice": id, "name": name, "mood": mood])
                slow.cancel()
                status = ""
                model.djSample(r)
            } catch {
                slow.cancel()
                status = "Couldn't make the sample: \(error.localizedDescription)"
            }
            busy = nil
            fetchAhead(mood: mood, chosen: id)
        }
    }

    private func chooseMood(_ m: String, voice: String) {
        guard let account = model.musicAccount else { return }
        model.setMusicSetting("djMood", m)
        let name = (voices ?? []).first { $0.id == voice }?.s("name") ?? "your DJ"
        Task {
            do {
                let r = try await Core.shared.obj("music.dj.sample", ["accountId": account, "voice": voice, "name": name, "mood": m])
                model.djSample(r)
            } catch {
                status = "Couldn't play the sample: \(error.localizedDescription)"
            }
            fetchAhead(mood: m, chosen: voice)
        }
    }
}

struct VoiceRow: View {
    let name: String
    let selected: Bool
    let busy: Bool
    let action: () -> Void
    @State private var hovering = false

    var body: some View {
        Button(action: action) {
            HStack(spacing: 10) {
                Image(systemName: selected ? "largecircle.fill.circle" : "circle").font(.system(size: 16))
                    .foregroundStyle(selected ? G.accent : G.dim)
                Text(name).font(.bodyLarge).foregroundStyle(G.text)
                Spacer()
                if busy { ProgressView().controlSize(.small).tint(G.accent) }
            }
            .padding(.vertical, 8).padding(.horizontal, 6)
            .background(RoundedRectangle(cornerRadius: 10, style: .continuous).fill(Color.white.opacity(hovering ? 0.05 : 0)))
            .contentShape(Rectangle())
        }
        .buttonStyle(PressStyle(scale: 0.98))
        .onHover { hovering = $0 }
    }
}
