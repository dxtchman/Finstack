import AppKit
import SwiftUI

// The DJ Deck, as Sonicwave's on a computer: the two waveforms across the top, deck A, the mixer and deck B, and the
// song list under them. Everything it shows is the core's (dj.deck.state, asked for every frame); every button,
// knob, fader, platter and key goes to the core, which plays it.

/// The deck colours (A cool blue, B warm amber, as on most DJ software) and the hot cues' colours.
enum DJ {
    static let a = Color(hex: "#3FB6F2")
    static let b = Color(hex: "#FF9F43")
    static func color(_ i: Int) -> Color { i == 0 ? a : b }
    static func name(_ i: Int) -> String { i == 0 ? "A" : "B" }
    static let hot = ["#E5484D", "#F76B15", "#FFC53D", "#46A758", "#12A594", "#3E63DD", "#8E4EC6", "#D6409F"].map { Color(hex: $0) }
    static let yellow = Color(hex: "#FFC53D")
    static let green = Color(hex: "#46A758")
    static let red = Color(hex: "#E5484D")
    static let well = Color(hex: "#12141A")
    static let key = Color(hex: "#1C1F27")
    static let low = Color(hex: "#2E6BFF")
    static let mid = Color(hex: "#FFA43A")
}

/// A number from the core's JSON, or nil (null, missing).
private func num(_ v: Any?) -> Double? { (v as? NSNumber)?.doubleValue }

/// What the core says every frame.
@MainActor
final class DeckLive: ObservableObject {
    @Published var state: JSON = [:]

    func deck(_ i: Int) -> JSON {
        let d = state.a("decks")
        return i < d.count ? d[i] : [:]
    }
    var midi: JSON { state.o("midi") }
    var learning: Bool { midi.b("learning") }
}

/// The DJ Deck page's side: asking the core, the waveforms kept as they load, the song list, the cards.
@MainActor
final class DeckModel: ObservableObject {
    static let shared = DeckModel()
    let live = DeckLive()

    @Published var browse: JSON = [:]
    @Published var hints: JSON = [:]
    @Published var help: [[String]] = []
    @Published var showKeys = false
    @Published var showSettings = false
    @Published var outputs: JSON = [:]
    @Published var toast: String?
    @Published var query = ""

    /// Each deck's waveform: three bytes (bass, mids, highs) a point, as much as has loaded.
    private(set) var waves: [[UInt8]] = [[], []]
    private var waveSong = ["", ""]
    private var waveBusy = [false, false]
    private var poll: Task<Void, Never>?
    private var toastTask: Task<Void, Never>?
    private var queryTask: Task<Void, Never>?
    private var lastMessage = -1
    private var browseVersion = -1
    private var browseAsk = 0
    private(set) var shown = false
    /// Presses, knobs and faders go to the core one after another, in order.
    private let commands = DispatchQueue(label: "firefin.deck")

    // ---------------------------------------------------------------- open and close

    func start() {
        guard !shown else { return }
        shown = true
        lastMessage = -1
        browseVersion = -1
        let account = AppModel.shared.musicAccount ?? ""
        Task {
            if let s = try? await Core.shared.obj("dj.deck.open", ["accountId": account]) { apply(s) }
            if let k = try? await Core.shared.obj("dj.deck.keys") {
                hints = k.o("hints")
                help = (k["help"] as? [[String]]) ?? []
            }
        }
        DjMidi.shared.start()
        poll?.cancel()
        poll = Task { [weak self] in
            while !Task.isCancelled {
                if let s = try? await Core.shared.obj("dj.deck.state") {
                    guard let self, self.shown else { break }
                    self.apply(s)
                }
                try? await Task.sleep(nanoseconds: 25_000_000)
            }
        }
    }

    func stop() {
        guard shown else { return }
        shown = false
        poll?.cancel()
        poll = nil
        showKeys = false
        showSettings = false
        DjMidi.shared.stop()
        commands.async { _ = Core.shared.callNow("dj.deck.close") }
    }

    private func apply(_ s: JSON) {
        live.state = s
        // Something to say (four seconds).
        let id = s.i("messageId")
        if id != lastMessage {
            if lastMessage >= 0, !s.s("message").isEmpty { show(s.s("message")) }
            lastMessage = id
        }
        let b = s.o("browse")
        if b.i("version") != browseVersion {
            browseVersion = b.i("version")
            ask([:])
        } else if browse["selected"] != nil, b.i("selected") != browse.i("selected") {
            browse["selected"] = b.i("selected")
        }
        for i in 0..<2 { keepWave(i, s.a("decks").count > i ? s.a("decks")[i] : [:]) }
    }

    func show(_ text: String) {
        withAnimation(.spring(response: 0.35, dampingFraction: 0.8)) { toast = text }
        toastTask?.cancel()
        toastTask = Task { [weak self] in
            try? await Task.sleep(nanoseconds: 4_000_000_000)
            if !Task.isCancelled { withAnimation(.easeOut(duration: 0.25)) { self?.toast = nil } }
        }
    }

    /// Asks for more of a deck's waveform as its song loads (a new song starts it again).
    private func keepWave(_ i: Int, _ d: JSON) {
        let song = (d["song"] as? JSON)?.id ?? ""
        let steps = d.i("waveSteps")
        if song != waveSong[i] || steps * 3 < waves[i].count {
            waveSong[i] = song
            waves[i] = []
        }
        guard !song.isEmpty, !waveBusy[i], steps * 3 > waves[i].count else { return }
        waveBusy[i] = true
        let from = waves[i].count / 3
        Task {
            defer { waveBusy[i] = false }
            guard let r = try? await Core.shared.obj("dj.deck.wave", ["deck": DJ.name(i), "from": from]),
                  waveSong[i] == song, r.i("from") == waves[i].count / 3,
                  let data = Data(base64Encoded: r.s("data")) else { return }
            waves[i].append(contentsOf: data)
        }
    }

    // ---------------------------------------------------------------- the controls

    private func send(_ method: String, _ params: JSON) {
        commands.async { _ = Core.shared.callNow(method, params) }
    }

    /// Learn: a control clicked on screen becomes the one the controller's next message is bound to. True when it was.
    func learnClick(_ cid: String) -> Bool {
        guard live.learning else { return false }
        send("dj.deck.midi.learn", ["target": cid])
        return true
    }

    /// A button pressed or let go.
    func press(_ cid: String, _ down: Bool) {
        if live.learning {
            if down { _ = learnClick(cid) }
            return
        }
        send("dj.deck.press", ["control": cid, "down": down])
    }

    /// Pressed and let go at once.
    func tap(_ cid: String) {
        if learnClick(cid) { return }
        send("dj.deck.press", ["control": cid])
    }

    /// A knob or fader, in its own units.
    func set(_ cid: String, _ value: Double) {
        send("dj.deck.set", ["control": cid, "value": value])
    }

    func jog(_ i: Int, _ turns: Double) {
        send("dj.deck.jog", ["deck": DJ.name(i), "turns": turns])
    }

    func load(_ i: Int, _ song: JSON) {
        send("dj.deck.load", ["deck": DJ.name(i), "song": song])
    }

    func toggleLearning() {
        send("dj.deck.midi.learn", ["on": !live.learning])
    }

    func preset(_ name: String) {
        send("dj.deck.midi.preset", ["name": name])
    }

    // ---------------------------------------------------------------- the song list

    /// Asks for the song list, changed by p (a tab, a search, a style, another set, a row chosen).
    func ask(_ p: JSON) {
        var params = p
        if let account = AppModel.shared.musicAccount { params["accountId"] = account }
        browseAsk += 1
        let n = browseAsk
        Task {
            guard let r = try? await Core.shared.obj("dj.deck.browse", params), n == browseAsk else { return }
            browse = r
            if p["tab"] != nil || p["query"] == nil { query = r.s("query") }
        }
    }

    func search(_ text: String) {
        queryTask?.cancel()
        queryTask = Task { [weak self] in
            try? await Task.sleep(nanoseconds: 250_000_000)
            if !Task.isCancelled { self?.ask(["query": text]) }
        }
    }

    func useSetSettings() {
        Task { _ = try? await Core.shared.obj("dj.deck.sets.apply") }
    }

    func queueSet() {
        Task { if let r = try? await Core.shared.obj("dj.deck.sets.queue") { browse = r } }
    }

    // ---------------------------------------------------------------- the cards

    func openSettings() {
        showSettings = true
        Task { outputs = (try? await Core.shared.obj("dj.deck.outputs")) ?? [:] }
    }

    func setHeadphones(_ id: String) {
        Task { outputs = (try? await Core.shared.obj("dj.deck.headphones", ["id": id])) ?? outputs }
    }

    // ---------------------------------------------------------------- the keyboard

    /// A key down or up while the deck shows: the core's keyboard layout. True when it was the deck's.
    func key(_ event: NSEvent) -> Bool {
        guard shown else { return false }
        let mods = event.modifierFlags.intersection(.deviceIndependentFlagsMask)
        if mods.contains(.command) || mods.contains(.control) || mods.contains(.option) { return false }
        // Typing in the search box is left alone.
        if event.window?.firstResponder is NSTextView { return false }
        if event.keyCode == 53 {
            guard event.type == .keyDown, showKeys || showSettings else { return false }
            showKeys = false
            showSettings = false
            return true
        }
        guard let name = Self.keyName(event) else { return false }
        let down = event.type == .keyDown
        if down && event.isARepeat { return true }
        let r = Core.shared.callNow("dj.deck.key", ["key": name, "down": down, "shift": mods.contains(.shift)]) as? JSON ?? [:]
        if down && r.b("help") { showKeys.toggle() }
        return r.b("handled") || r["help"] != nil
    }

    private static func keyName(_ e: NSEvent) -> String? {
        switch e.keyCode {
        case 123: return "left"
        case 124: return "right"
        case 125: return "down"
        case 126: return "up"
        case 49: return "space"
        case 36, 76: return "enter"
        case 122: return "f1"
        case 120: return "f2"
        case 99: return "f3"
        case 118: return "f4"
        case 96: return "f5"
        case 97: return "f6"
        case 98: return "f7"
        case 100: return "f8"
        case 101: return "f9"
        case 109: return "f10"
        case 103: return "f11"
        case 111: return "f12"
        default:
            // The key itself, without Shift (Shift+/ is "/" with shift).
            guard let c = e.characters(byApplyingModifiers: [])?.lowercased(), c.count == 1 else { return nil }
            return c
        }
    }
}

// ==================================================================================================== the page

struct DjDeckPage: View {
    @EnvironmentObject var app: AppModel
    @ObservedObject private var model = DeckModel.shared

    var body: some View {
        GeometryReader { g in
            let waveH = min(max(g.size.height * 0.10, 52), 120)
            let mixerW = min(max(g.size.width * 0.2, 256), 340)
            let deckW = (g.size.width - 20 - mixerW - 16) / 2
            let p = min(deckW - 62 - 330, g.size.height * 0.34, 300)
            let platter = p < 100 ? 0 : p
            let deckH = max(platter + 70, 300)
            VStack(spacing: 0) {
                DeckTopRow()
                LearnBar()
                VStack(spacing: 4) {
                    ZoomWave(i: 0).frame(height: waveH)
                    ZoomWave(i: 1).frame(height: waveH)
                }
                .padding(.top, 4)
                HStack(spacing: 0) {
                    DeckPanel(i: 0, platter: platter)
                    DeckMixer().frame(width: mixerW).padding(.horizontal, 8)
                    DeckPanel(i: 1, platter: platter)
                }
                .frame(height: deckH)
                .padding(.top, 8)
                DeckBrowser()
                    .padding(.vertical, 8)
            }
            .padding(.horizontal, 10)
            .frame(width: g.size.width, height: g.size.height)
        }
        .environmentObject(model.live)
        .contentShape(Rectangle())
        .onTapGesture { NSApp.keyWindow?.makeFirstResponder(nil) }
        .overlay(alignment: .top) {
            if let t = model.toast {
                Text(t).font(.bodyMedium).foregroundStyle(G.text)
                    .padding(.horizontal, 16).padding(.vertical, 10)
                    .floatingGlass(RoundedRectangle(cornerRadius: 12, style: .continuous), tint: 0.5)
                    .padding(.top, 56)
                    .transition(.move(edge: .top).combined(with: .opacity))
                    .onTapGesture { model.toast = nil }
            }
        }
        .overlay {
            if model.showKeys { KeysCard() }
            if model.showSettings { DeckSettingsCard().environmentObject(model.live) }
        }
        .onAppear { model.start() }
        .onDisappear { model.stop() }
    }
}

/// Back, the title, the output, and the deck's switches: quantize, the crossfader's curve, the controller (Learn),
/// the keys and the settings.
struct DeckTopRow: View {
    @EnvironmentObject var live: DeckLive
    @ObservedObject private var model = DeckModel.shared

    var body: some View {
        let s = live.state
        let controller = (live.midi["devices"] as? [String])?.first
        HStack(spacing: 6) {
            BackButton()
            Text("DJ Deck").font(.system(size: 18, weight: .bold)).foregroundStyle(G.text).lineLimit(1).padding(.leading, 4)
            Text(s.s("output")).font(.bodySmall).foregroundStyle(G.dim).lineLimit(1).padding(.leading, 10)
            Spacer(minLength: 8)
            DeckChip(text: "Quantize", on: s.b("quantize"), cid: "mix.quantize") { model.tap("mix.quantize") }
            DeckChip(text: s.s("curveText").isEmpty ? "Smooth fade" : s.s("curveText"), on: s.b("sharpCurve"), cid: "mix.curve") {
                model.tap("mix.curve")
            }
            DeckChip(text: live.learning ? "Learning…" : controller ?? "No controller", on: live.learning || controller != nil, cid: nil) {
                model.toggleLearning()
            }
            HeaderButton(icon: "keyboard", label: "Keyboard keys") { model.showKeys = true }
            HeaderButton(icon: "gearshape.fill", label: "DJ Deck settings") { model.openSettings() }
        }
        .frame(height: 50)
        .padding(.top, 4)
    }
}

/// While learning: what to do next.
struct LearnBar: View {
    @EnvironmentObject var live: DeckLive

    var body: some View {
        if live.learning {
            Text(live.midi.s("learnText"))
                .font(.system(size: 13, weight: .semibold)).foregroundStyle(.black)
                .frame(maxWidth: .infinity, alignment: .leading)
                .padding(.horizontal, 16).padding(.vertical, 6)
                .background(RoundedRectangle(cornerRadius: 8, style: .continuous).fill(DJ.yellow))
                .padding(.top, 4)
        }
    }
}

/// A switch in the top row: lit (white) when on.
struct DeckChip: View {
    @EnvironmentObject var live: DeckLive
    let text: String
    let on: Bool
    let cid: String?
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            Text(text).font(.system(size: 12, weight: .semibold)).lineLimit(1)
                .foregroundStyle(on ? G.onAccent : G.dim)
                .padding(.horizontal, 12).padding(.vertical, 6)
                .background(Capsule().fill(on ? G.accent : Color.white.opacity(0.07)))
                .overlay(GlassEdge(shape: Capsule(), strength: on ? 0.4 : 0.8))
                .clipShape(Capsule())
                .learnable(cid ?? "")
        }
        .buttonStyle(PressStyle())
        .hoverGlow()
    }
}

// ==================================================================================================== pieces

/// While learning: an outline on each control (yellow the one picked, green the ones already bound).
struct Learnable: ViewModifier {
    @EnvironmentObject var live: DeckLive
    let cid: String
    var corner: CGFloat = 6

    func body(content: Content) -> some View {
        content.overlay {
            if live.learning && !cid.isEmpty {
                let target = live.midi.s("learnTarget") == cid
                let bound = (live.midi["bound"] as? [String] ?? []).contains(cid)
                RoundedRectangle(cornerRadius: corner)
                    .strokeBorder(target ? DJ.yellow : bound ? DJ.green.opacity(0.7) : Color.white.opacity(0.25), lineWidth: 2)
                    .allowsHitTesting(false)
            }
        }
    }
}

extension View {
    func learnable(_ cid: String, corner: CGFloat = 6) -> some View { modifier(Learnable(cid: cid, corner: corner)) }
}

/// The keyboard key that does this, printed small on the control.
struct KeyHint: View {
    @EnvironmentObject var live: DeckLive
    @ObservedObject private var model = DeckModel.shared
    let cid: String

    var body: some View {
        let k = model.hints.s(cid)
        if live.state.b("computer") && !k.isEmpty {
            Text(k).font(.system(size: 9, weight: .bold, design: .monospaced)).foregroundStyle(.white.opacity(0.75))
                .padding(.horizontal, 3)
                .background(RoundedRectangle(cornerRadius: 3).fill(Color.black.opacity(0.45)))
                .padding(2)
                .allowsHitTesting(false)
        }
    }
}

/// A button that acts on press and on release (cue and hot cues play while held), lit when its function is on.
struct DjButton: View {
    var label = ""
    var icon: String?
    let cid: String
    let lit: Bool
    let color: Color
    var height: CGFloat = 44
    var hint = true
    @State private var pressed = false

    var body: some View {
        let shape = RoundedRectangle(cornerRadius: 8, style: .continuous)
        ZStack {
            shape.fill(lit ? color : pressed ? color.opacity(0.35) : DJ.key.opacity(0.85))
            shape.strokeBorder(color.opacity(lit ? 0 : 0.35), lineWidth: 1)
            if let icon {
                Image(systemName: icon).font(.system(size: 18, weight: .semibold)).foregroundStyle(lit ? Color.black : G.text)
            } else {
                Text(label).font(.system(size: 12, weight: .bold)).lineLimit(1).minimumScaleFactor(0.7)
                    .foregroundStyle(lit ? Color.black : G.text)
            }
        }
        .frame(maxWidth: .infinity)
        .frame(height: height)
        .overlay(alignment: .topTrailing) { if hint { KeyHint(cid: cid) } }
        .learnable(cid, corner: 8)
        .contentShape(shape)
        .gesture(DragGesture(minimumDistance: 0)
            .onChanged { _ in
                guard !pressed else { return }
                pressed = true
                DeckModel.shared.press(cid, true)
            }
            .onEnded { _ in
                pressed = false
                DeckModel.shared.press(cid, false)
            })
    }
}

/// The deck's letter in its colour.
struct DeckTag: View {
    let i: Int

    var body: some View {
        Text(DJ.name(i)).font(.system(size: 11, weight: .heavy)).foregroundStyle(.black)
            .padding(.horizontal, 6).padding(.vertical, 1)
            .background(RoundedRectangle(cornerRadius: 4).fill(DJ.color(i)))
    }
}

/// A knob: drag up or down to turn it, double-click to put it back. value 0..1; bipolar knobs light from the middle.
struct DeckKnob: View {
    let value: Double
    var bipolar = true
    let label: String
    let cid: String
    var size: CGFloat = 30
    var color: Color = G.accent
    let onChange: (Double) -> Void
    let onReset: () -> Void
    @State private var from: Double?
    @State private var local: Double?
    @State private var lastTap = Date.distantPast

    var body: some View {
        let v = min(1, max(0, local ?? value))
        VStack(spacing: 2) {
            ZStack {
                Circle().fill(DJ.key)
                Circle().trim(from: 0, to: 0.75).stroke(Color.white.opacity(0.12), style: StrokeStyle(lineWidth: 3, lineCap: .round))
                    .rotationEffect(.degrees(135)).padding(2)
                Circle().trim(from: bipolar ? min(0.5, v) * 0.75 : 0, to: (bipolar ? max(0.5, v) : v) * 0.75)
                    .stroke(color, style: StrokeStyle(lineWidth: 3, lineCap: .round))
                    .rotationEffect(.degrees(135)).padding(2)
                Capsule().fill(G.text).frame(width: 2, height: size * 0.3)
                    .offset(y: -size * 0.2)
                    .rotationEffect(.degrees(135 + v * 270 + 90))
            }
            .frame(width: size, height: size)
            .learnable(cid, corner: size / 2)
            .contentShape(Circle())
            .gesture(DragGesture(minimumDistance: 0)
                .onChanged { g in
                    if from == nil {
                        if DeckModel.shared.learnClick(cid) { from = -1; return }
                        from = v
                    }
                    guard let start = from, start >= 0 else { return }
                    let nv = min(1, max(0, start - Double(g.translation.height) / 150))
                    if abs(g.translation.height) > 1 {
                        local = nv
                        onChange(nv)
                    }
                }
                .onEnded { g in
                    let wasLearning = from == -1
                    from = nil
                    local = nil
                    guard !wasLearning, abs(g.translation.height) < 3 else { return }
                    if Date().timeIntervalSince(lastTap) < 0.35 { onReset() }
                    lastTap = Date()
                })
            Text(label).font(.system(size: 9, weight: .bold)).foregroundStyle(G.dim).lineLimit(1)
        }
        .help(label)
    }
}

/// A fader, up and down (1 at the top) or across (1 at the right); double-click puts it back.
struct DeckSlider: View {
    let value: Double
    let cid: String
    let color: Color
    var vertical = true
    var center = false
    let onChange: (Double) -> Void
    let onReset: () -> Void
    @State private var local: Double?
    @State private var started = false
    @State private var learn = false
    @State private var moved = false
    @State private var lastTap = Date.distantPast

    var body: some View {
        GeometryReader { g in
            let v = CGFloat(min(1, max(0, local ?? value)))
            let len = vertical ? g.size.height : g.size.width
            let thumb: CGFloat = 14
            ZStack {
                if vertical {
                    Capsule().fill(Color.black.opacity(0.55)).frame(width: 4)
                    if center { Rectangle().fill(Color.white.opacity(0.3)).frame(width: 18, height: 1) }
                    RoundedRectangle(cornerRadius: 3).fill(Color(hex: "#D9DBE1"))
                        .overlay(Rectangle().fill(color).frame(height: 2))
                        .frame(width: min(g.size.width, 30), height: thumb)
                        .position(x: g.size.width / 2, y: thumb / 2 + (len - thumb) * (1 - v))
                } else {
                    Capsule().fill(Color.black.opacity(0.55)).frame(height: 4)
                    if center { Rectangle().fill(Color.white.opacity(0.3)).frame(width: 1, height: 18) }
                    RoundedRectangle(cornerRadius: 3).fill(Color(hex: "#D9DBE1"))
                        .overlay(Rectangle().fill(color).frame(width: 2))
                        .frame(width: thumb + 6, height: min(g.size.height, 26))
                        .position(x: (thumb + 6) / 2 + (len - thumb - 6) * v, y: g.size.height / 2)
                }
            }
            .frame(width: g.size.width, height: g.size.height)
            .contentShape(Rectangle())
            .gesture(DragGesture(minimumDistance: 0)
                .onChanged { d in
                    if !started {
                        started = true
                        moved = false
                        learn = DeckModel.shared.learnClick(cid)
                    }
                    guard !learn else { return }
                    let at = vertical ? Double(1 - d.location.y / max(len, 1)) : Double(d.location.x / max(len, 1))
                    let nv = min(1, max(0, at))
                    if abs(d.translation.width) + abs(d.translation.height) > 2 { moved = true }
                    if moved {
                        local = nv
                        onChange(nv)
                    }
                }
                .onEnded { _ in
                    started = false
                    local = nil
                    guard !learn, !moved else { return }
                    if Date().timeIntervalSince(lastTap) < 0.35 { onReset() }
                    lastTap = Date()
                })
        }
        .learnable(cid)
    }
}

/// A level meter, bottom up.
struct DeckMeter: View {
    let level: Double

    var body: some View {
        GeometryReader { g in
            let f = min(1, max(0, level))
            ZStack(alignment: .bottom) {
                RoundedRectangle(cornerRadius: 3).fill(Color.black.opacity(0.6))
                LinearGradient(colors: [DJ.green, DJ.yellow, DJ.red], startPoint: .bottom, endPoint: .top)
                    .frame(height: g.size.height)
                    .mask(alignment: .bottom) { Rectangle().frame(height: g.size.height * f) }
            }
            .clipShape(RoundedRectangle(cornerRadius: 3))
        }
    }
}

/// "4", "1/2": a loop's length, as the core words it.
private func loopWord(_ d: JSON) -> String { d.s("loopText").isEmpty ? "4" : d.s("loopText") }

// ==================================================================================================== waveforms

/// The scrolling waveform: 12 seconds across, the playhead in the middle, bass blue, mids orange, highs white, the
/// beat grid (brighter every four), the cue and hot cues, the loop. Drag it to move the song like a record.
struct ZoomWave: View {
    @EnvironmentObject var live: DeckLive
    let i: Int
    @State private var lastX: CGFloat?

    var body: some View {
        let d = live.deck(i)
        let wave = DeckModel.shared.waves[i]
        let deck = i
        GeometryReader { g in
            Canvas { ctx, size in Self.draw(ctx, size, d, wave, deck) }
                .contentShape(Rectangle())
                .gesture(DragGesture(minimumDistance: 0)
                    .onChanged { v in
                        guard d["song"] is JSON else { return }
                        if lastX == nil {
                            lastX = v.location.x
                            DeckModel.shared.press("\(DJ.name(i)).jogTouch", true)
                            return
                        }
                        let dx = v.location.x - (lastX ?? v.location.x)
                        lastX = v.location.x
                        // Dragging left moves the song forward under the playhead, like pushing a record.
                        DeckModel.shared.jog(i, -Double(dx) * (12.0 / Double(max(g.size.width, 1))) / 1.8)
                    }
                    .onEnded { _ in
                        if lastX != nil { DeckModel.shared.press("\(DJ.name(i)).jogTouch", false) }
                        lastX = nil
                    })
        }
        .background(RoundedRectangle(cornerRadius: 10, style: .continuous).fill(DJ.well.opacity(0.9)))
        .overlay(GlassEdge(shape: RoundedRectangle(cornerRadius: 10, style: .continuous), strength: 0.5))
        .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
        .overlay(alignment: .topLeading) { DeckTag(i: i).padding(6) }
    }

    nonisolated private static func draw(_ ctx: GraphicsContext, _ size: CGSize, _ d: JSON, _ wave: [UInt8], _ i: Int) {
        guard d["song"] is JSON else { return }
        let color = DJ.color(i)
        let w = Double(size.width), h = Double(size.height), mid = h / 2
        let window = 12.0
        let perPx = window / max(w, 1)
        let center = w / 2
        let start = d.d("pos") - center * perPx
        // The loop.
        if let a = num(d["loopIn"]), let b = num(d["loopOut"]), b > a {
            let x0 = (a - start) / perPx, x1 = (b - start) / perPx
            ctx.fill(Path(CGRect(x: x0, y: 0, width: x1 - x0, height: h)), with: .color(color.opacity(d.b("looping") ? 0.22 : 0.08)))
        }
        // The waveform: three filled outlines, two points a pixel.
        let steps = wave.count / 3
        let perSec = d.d("wavePerSec")
        if steps > 0 && perSec > 0 {
            let n = Int(w / 2) + 2
            var env = [[Double]](repeating: [Double](repeating: 0, count: n), count: 3)
            for c in 0..<n {
                let t0 = start + Double(c) * 2 * perPx
                let s0 = Int((t0 * perSec).rounded(.down))
                let s1 = max(s0 + 1, Int(((t0 + 2 * perPx) * perSec).rounded(.down)))
                var lo = 0, md = 0, hi = 0
                if s1 > 0 && s0 < steps {
                    for s in max(0, s0)..<min(steps, s1) {
                        lo = max(lo, Int(wave[s * 3]))
                        md = max(md, Int(wave[s * 3 + 1]))
                        hi = max(hi, Int(wave[s * 3 + 2]))
                    }
                }
                env[0][c] = Double(lo) / 255 * mid * 0.98
                env[1][c] = Double(md) / 255 * mid * 0.8
                env[2][c] = Double(hi) / 255 * mid * 0.55
            }
            let colors: [Color] = [DJ.low.opacity(0.92), DJ.mid.opacity(0.92), Color.white.opacity(0.85)]
            for band in 0..<3 {
                var p = Path()
                p.move(to: CGPoint(x: 0, y: mid - env[band][0]))
                for c in 1..<n { p.addLine(to: CGPoint(x: Double(c) * 2, y: mid - env[band][c])) }
                for c in stride(from: n - 1, through: 0, by: -1) { p.addLine(to: CGPoint(x: Double(c) * 2, y: mid + env[band][c])) }
                p.closeSubpath()
                ctx.fill(p, with: .color(colors[band]))
            }
        }
        // What's been played is dimmer.
        ctx.fill(Path(CGRect(x: 0, y: 0, width: center, height: h)), with: .color(DJ.well.opacity(0.45)))
        // The beat grid: a line on every beat, a brighter one every four.
        let beat = d.d("beat"), phase = d.d("phase")
        if beat > 0 {
            var b = ((start - phase) / beat).rounded(.up)
            while true {
                let fx = (phase + b * beat - start) / perPx
                if fx > w { break }
                let k = Int(b)
                let bar = ((k % 4) + 4) % 4 == 0
                var line = Path()
                line.move(to: CGPoint(x: fx, y: 0))
                line.addLine(to: CGPoint(x: fx, y: bar ? h : h * 0.18))
                if !bar {
                    line.move(to: CGPoint(x: fx, y: h * 0.82))
                    line.addLine(to: CGPoint(x: fx, y: h))
                }
                ctx.stroke(line, with: .color(.white.opacity(bar ? 0.5 : 0.18)), lineWidth: bar ? 1.6 : 1)
                b += 1
            }
        }
        // The cue and the hot cues.
        func marker(_ at: Double, _ c: Color) {
            let mx = (at - start) / perPx
            guard mx > -4 && mx < w + 4 else { return }
            var line = Path()
            line.move(to: CGPoint(x: mx, y: 0))
            line.addLine(to: CGPoint(x: mx, y: h))
            ctx.stroke(line, with: .color(c), lineWidth: 2)
            ctx.fill(Path(ellipseIn: CGRect(x: mx - 4, y: 1, width: 8, height: 8)), with: .color(c))
        }
        marker(d.d("cue"), .white.opacity(0.8))
        let hot = d["hot"] as? [Any] ?? []
        for k in 0..<min(8, hot.count) { if let at = num(hot[k]) { marker(at, DJ.hot[k]) } }
        // The playhead.
        var head = Path()
        head.move(to: CGPoint(x: center, y: 0))
        head.addLine(to: CGPoint(x: center, y: h))
        ctx.stroke(head, with: .color(color), lineWidth: 2.5)
        // Still loading: the part not here yet is dimmed.
        if d.b("loading") {
            let lx = max(0, (d.d("loaded") - start) / perPx)
            if lx < w { ctx.fill(Path(CGRect(x: lx, y: 0, width: w - lx, height: h)), with: .color(.black.opacity(0.35))) }
        }
    }
}

/// The whole song small: where the deck is, the cue points, what's still loading. Click to jump.
struct DeckOverview: View {
    @EnvironmentObject var live: DeckLive
    let i: Int

    var body: some View {
        let d = live.deck(i)
        let wave = DeckModel.shared.waves[i]
        let deck = i
        GeometryReader { g in
            Canvas { ctx, size in Self.draw(ctx, size, d, wave, deck) }
                .contentShape(Rectangle())
                .onTapGesture(coordinateSpace: .local) { p in
                    if DeckModel.shared.learnClick("\(DJ.name(i)).overview") { return }
                    DeckModel.shared.set("\(DJ.name(i)).seek", Double(p.x / max(g.size.width, 1)))
                }
        }
        .background(RoundedRectangle(cornerRadius: 6).fill(DJ.well.opacity(0.9)))
        .clipShape(RoundedRectangle(cornerRadius: 6))
    }

    nonisolated private static func draw(_ ctx: GraphicsContext, _ size: CGSize, _ d: JSON, _ wave: [UInt8], _ i: Int) {
        guard d["song"] is JSON else { return }
        let w = Double(size.width), h = Double(size.height), mid = h / 2
        let total = max(d.d("duration"), 0.001)
        let steps = wave.count / 3
        let stepsAll = total * d.d("wavePerSec")
        if steps > 0 && stepsAll > 0 {
            let n = Int(w / 2) + 1
            var lo = [Double](repeating: 0, count: n), md = [Double](repeating: 0, count: n)
            for c in 0..<n {
                let s0 = Int(Double(c) * 2 / w * stepsAll)
                let s1 = max(s0 + 1, Int(Double(c + 1) * 2 / w * stepsAll))
                var a = 0, b = 0
                if s0 < steps { for s in s0..<min(steps, s1) { a = max(a, Int(wave[s * 3])); b = max(b, Int(wave[s * 3 + 1])) } }
                lo[c] = Double(a) / 255 * mid
                md[c] = Double(b) / 255 * mid * 0.7
            }
            for (e, col) in [(lo, DJ.low.opacity(0.9)), (md, DJ.mid.opacity(0.75))] {
                var p = Path()
                p.move(to: CGPoint(x: 0, y: mid - e[0]))
                for c in 1..<n { p.addLine(to: CGPoint(x: Double(c) * 2, y: mid - e[c])) }
                for c in stride(from: n - 1, through: 0, by: -1) { p.addLine(to: CGPoint(x: Double(c) * 2, y: mid + e[c])) }
                p.closeSubpath()
                ctx.fill(p, with: .color(col))
            }
        }
        let px = d.d("pos") / total * w
        ctx.fill(Path(CGRect(x: 0, y: 0, width: px, height: h)), with: .color(DJ.well.opacity(0.5)))
        func line(_ x: Double, _ c: Color, _ width: Double) {
            var p = Path()
            p.move(to: CGPoint(x: x, y: 0))
            p.addLine(to: CGPoint(x: x, y: h))
            ctx.stroke(p, with: .color(c), lineWidth: width)
        }
        let hot = d["hot"] as? [Any] ?? []
        for k in 0..<min(8, hot.count) { if let at = num(hot[k]) { line(at / total * w, DJ.hot[k], 1.5) } }
        line(d.d("cue") / total * w, .white.opacity(0.7), 1)
        if d.b("loading") {
            let lx = d.d("loaded") / total * w
            ctx.fill(Path(CGRect(x: lx, y: 0, width: max(0, w - lx), height: h)), with: .color(.black.opacity(0.5)))
        }
        line(px, DJ.color(i), 2)
    }
}

// ==================================================================================================== a deck

/// A deck: deck A's platter and tempo fader on the left with its controls on the right; deck B the mirror image,
/// so both platters sit outside.
struct DeckPanel: View {
    @EnvironmentObject var live: DeckLive
    let i: Int
    let platter: CGFloat

    var body: some View {
        let color = DJ.color(i)
        let shape = RoundedRectangle(cornerRadius: 14, style: .continuous)
        HStack(spacing: 10) {
            if i == 0 { side }
            controls
            if i == 1 { side }
        }
        .padding(10)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .glassCard(shape)
        .overlay(shape.strokeBorder(color.opacity(0.25), lineWidth: 1))
    }

    private var side: some View {
        HStack(spacing: 6) {
            if i == 1 { TempoFader(i: i).frame(width: 52) }
            if platter > 0 { Platter(i: i, size: platter) }
            if i == 0 { TempoFader(i: i).frame(width: 52) }
        }
    }

    private var controls: some View {
        let d = live.deck(i)
        let n = DJ.name(i)
        let color = DJ.color(i)
        return VStack(spacing: 0) {
            VStack(spacing: 6) {
                DeckHeader(i: i)
                DeckOverview(i: i).frame(height: 34)
            }
            Spacer(minLength: 6)
            HStack(spacing: 8) {
                DjButton(label: "CUE", cid: "\(n).cue", lit: d.b("cueHeld") || d.i("hotHeld") >= 0, color: DJ.yellow)
                DjButton(icon: d.b("playing") ? "pause.fill" : "play.fill", cid: "\(n).play", lit: d.b("playing"), color: DJ.green)
                    .layoutPriority(1)
                DjButton(label: "SYNC", cid: "\(n).sync", lit: d.b("sync"), color: color)
                DjButton(label: "KEY", cid: "\(n).keylock", lit: d.b("keylock"), color: color)
            }
            Spacer(minLength: 6)
            HotCues(i: i)
            Spacer(minLength: 6)
            LoopRow(i: i)
        }
        .frame(maxWidth: .infinity)
    }
}

/// The song's cover, title, artist (or how it's loading), its tempo now and how far it's moved, then the times.
struct DeckHeader: View {
    @EnvironmentObject var live: DeckLive
    let i: Int

    var body: some View {
        let d = live.deck(i)
        let song = d["song"] as? JSON
        VStack(spacing: 4) {
            HStack(spacing: 10) {
                Group {
                    if let song { MusicCover(url: song.image, size: 48, corner: 6) } else { RoundedRectangle(cornerRadius: 6).fill(DJ.key) }
                }
                .frame(width: 48, height: 48)
                VStack(alignment: .leading, spacing: 1) {
                    Text(d.s("title").isEmpty ? "Load a song" : d.s("title")).font(.system(size: 15, weight: .semibold))
                        .foregroundStyle(song != nil ? G.text : G.dim).lineLimit(1)
                    Text(d.s("subtitle")).font(.system(size: 12))
                        .foregroundStyle(d.s("error").isEmpty ? G.dim : DJ.red).lineLimit(1)
                }
                .frame(maxWidth: .infinity, alignment: .leading)
                VStack(alignment: .trailing, spacing: 0) {
                    Text(d.s("bpmText").isEmpty ? "— BPM" : d.s("bpmText"))
                        .font(.system(size: 20, weight: .bold, design: .monospaced))
                        .foregroundStyle(d.b("sync") ? DJ.color(i) : G.text)
                    Text("\(d.s("tempoText"))  ±\(d.i("range"))")
                        .font(.system(size: 11, design: .monospaced)).foregroundStyle(G.dim)
                }
            }
            HStack {
                Text(d.s("clock").isEmpty ? "0:00" : d.s("clock")).font(.system(size: 12, design: .monospaced)).foregroundStyle(G.text)
                Spacer()
                if d.b("looping") {
                    Text("LOOP \(loopWord(d))").font(.system(size: 11, weight: .bold)).foregroundStyle(DJ.color(i))
                }
                Spacer()
                Text(d.s("remaining").isEmpty ? "-0:00" : d.s("remaining")).font(.system(size: 12, design: .monospaced)).foregroundStyle(G.dim)
            }
        }
    }
}

/// The platter: the song's cover on a record, turning with the music; touch and turn it to scratch.
struct Platter: View {
    @EnvironmentObject var live: DeckLive
    let i: Int
    let size: CGFloat
    @State private var last: Double?
    @State private var learn = false

    var body: some View {
        let d = live.deck(i)
        let song = d["song"] as? JSON
        let angle = d.d("angle")
        let color = DJ.color(i)
        let cid = "\(DJ.name(i)).jog"
        ZStack {
            Circle().fill(Color(hex: "#0E0F13"))
            if let song {
                MusicCover(url: song.image, size: size * 0.88, round: true)
                    .rotationEffect(.degrees(angle))
            }
            // The grooves don't move (a record's grooves look still while it turns).
            Canvas { ctx, s in
                let r = min(s.width, s.height) / 2
                let c = CGPoint(x: s.width / 2, y: s.height / 2)
                var rr = r * 0.93
                var k = 0
                while rr > r * 0.32 {
                    ctx.stroke(Path(ellipseIn: CGRect(x: c.x - rr, y: c.y - rr, width: rr * 2, height: rr * 2)),
                               with: .color(.black.opacity(k % 9 == 0 ? 0.18 : 0.06)), lineWidth: 1.2)
                    rr -= max(r * 0.014, 2.4)
                    k += 1
                }
                let edge = r * 0.97
                ctx.stroke(Path(ellipseIn: CGRect(x: c.x - edge, y: c.y - edge, width: edge * 2, height: edge * 2)),
                           with: .color(.black.opacity(0.6)), lineWidth: r * 0.06)
                let hole = r * 0.05
                ctx.fill(Path(ellipseIn: CGRect(x: c.x - hole, y: c.y - hole, width: hole * 2, height: hole * 2)), with: .color(Color(hex: "#0B0B0D")))
            }
            .allowsHitTesting(false)
            // The marker on the rim (the "sticker" DJs watch).
            Capsule().fill(color).frame(width: size * 0.045, height: size * 0.08)
                .offset(y: -size * 0.44)
                .rotationEffect(.degrees(song != nil ? angle : 0))
            if d.b("touching") {
                Circle().strokeBorder(color.opacity(0.5), lineWidth: size * 0.015)
            }
        }
        .frame(width: size, height: size)
        .overlay(alignment: .bottom) { KeyHint(cid: cid) }
        .learnable(cid, corner: size / 2)
        .contentShape(Circle())
        .gesture(DragGesture(minimumDistance: 0)
            .onChanged { v in
                let c = Double(size) / 2
                let a = atan2(Double(v.location.y) - c, Double(v.location.x) - c)
                guard let from = last else {
                    learn = DeckModel.shared.learnClick(cid)
                    last = a
                    if !learn && song != nil { DeckModel.shared.press("\(DJ.name(i)).jogTouch", true) }
                    return
                }
                guard !learn, song != nil else { return }
                var da = a - from
                if da > .pi { da -= 2 * .pi }
                if da < -.pi { da += 2 * .pi }
                last = a
                DeckModel.shared.jog(i, da / (2 * .pi))
            }
            .onEnded { _ in
                if !learn && song != nil { DeckModel.shared.press("\(DJ.name(i)).jogTouch", false) }
                last = nil
                learn = false
            })
    }
}

/// The tempo fader: down is faster, as on DJ decks; the range under it (click to change it) and fine steps.
struct TempoFader: View {
    @EnvironmentObject var live: DeckLive
    let i: Int

    var body: some View {
        let d = live.deck(i)
        let n = DJ.name(i)
        VStack(spacing: 4) {
            Text("TEMPO").font(.system(size: 9, weight: .bold)).foregroundStyle(G.dim)
            DeckSlider(value: (1 - min(1, max(-1, d.d("tempo")))) / 2, cid: "\(n).tempo", color: DJ.color(i), center: true,
                       onChange: { DeckModel.shared.set("\(n).tempo", 1 - $0 * 2) },
                       onReset: { DeckModel.shared.tap("\(n).tempoReset") })
                .frame(width: 40)
            Text(d.s("rangeText").isEmpty ? "±8%" : d.s("rangeText")).font(.system(size: 11)).foregroundStyle(G.dim)
                .padding(4)
                .contentShape(Rectangle())
                .onTapGesture { DeckModel.shared.tap("\(n).range") }
                .learnable("\(n).range")
            HStack(spacing: 2) {
                SmallKey(cid: "\(n).tempoDown", label: "–")
                SmallKey(cid: "\(n).tempoUp", label: "+")
            }
        }
    }
}

struct SmallKey: View {
    let cid: String
    let label: String
    @State private var pressed = false

    var body: some View {
        Text(label).font(.system(size: 13, weight: .bold)).foregroundStyle(G.text)
            .frame(width: 24, height: 24)
            .background(RoundedRectangle(cornerRadius: 5).fill(pressed ? Color.white.opacity(0.2) : DJ.key))
            .learnable(cid, corner: 5)
            .contentShape(Rectangle())
            .gesture(DragGesture(minimumDistance: 0)
                .onChanged { _ in
                    guard !pressed else { return }
                    pressed = true
                    DeckModel.shared.press(cid, true)
                }
                .onEnded { _ in
                    pressed = false
                    DeckModel.shared.press(cid, false)
                })
    }
}

/// The eight hot cue pads, in two rows: an empty one sets a cue, a set one jumps there; held for a second, it clears.
struct HotCues: View {
    @EnvironmentObject var live: DeckLive
    let i: Int

    var body: some View {
        let d = live.deck(i)
        let hot = d["hot"] as? [Any] ?? []
        VStack(spacing: 6) {
            ForEach(0..<2, id: \.self) { r in
                HStack(spacing: 6) {
                    ForEach(r * 4..<r * 4 + 4, id: \.self) { k in
                        HotPad(i: i, k: k, set: k < hot.count && num(hot[k]) != nil)
                    }
                }
            }
        }
    }
}

struct HotPad: View {
    let i: Int
    let k: Int
    let set: Bool
    @State private var held: Date?

    var body: some View {
        let cid = "\(DJ.name(i)).hot\(k + 1)"
        let shape = RoundedRectangle(cornerRadius: 6, style: .continuous)
        ZStack {
            shape.fill(set ? DJ.hot[k].opacity(held != nil ? 1 : 0.75) : DJ.key.opacity(0.85))
            shape.strokeBorder(DJ.hot[k].opacity(set ? 0 : 0.4), lineWidth: 1)
            Text("\(k + 1)").font(.system(size: 13, weight: .bold)).foregroundStyle(set ? Color.black : G.dim)
        }
        .frame(maxWidth: .infinity)
        .frame(height: 34)
        .overlay(alignment: .topTrailing) { KeyHint(cid: cid) }
        .learnable(cid)
        .contentShape(shape)
        .gesture(DragGesture(minimumDistance: 0)
            .onChanged { _ in
                guard held == nil else { return }
                held = Date()
                DeckModel.shared.press(cid, true)
            }
            .onEnded { _ in
                let long = held.map { Date().timeIntervalSince($0) > 0.9 } ?? false
                held = nil
                DeckModel.shared.press(cid, false)
                // Held for a second: clears it.
                if long && set { DeckModel.shared.tap(cid + ".clear") }
            })
    }
}

/// Loop in, loop out, half, the loop (its length on it), double, and beat jumps back and forward.
struct LoopRow: View {
    @EnvironmentObject var live: DeckLive
    let i: Int

    var body: some View {
        let d = live.deck(i)
        let n = DJ.name(i)
        let c = DJ.color(i)
        HStack(spacing: 6) {
            DjButton(label: "IN", cid: "\(n).loopIn", lit: false, color: c, height: 32).layoutPriority(0.8)
            DjButton(label: "OUT", cid: "\(n).loopOut", lit: false, color: c, height: 32).layoutPriority(0.8)
            DjButton(label: "½", cid: "\(n).loopHalf", lit: false, color: c, height: 32)
            DjButton(label: "LOOP \(loopWord(d))", cid: "\(n).loop", lit: d.b("looping"), color: c, height: 32).layoutPriority(1.4)
            DjButton(label: "×2", cid: "\(n).loopDouble", lit: false, color: c, height: 32)
            DjButton(icon: "backward.fill", cid: "\(n).jumpBack", lit: false, color: c, height: 32)
            DjButton(icon: "forward.fill", cid: "\(n).jumpFwd", lit: false, color: c, height: 32)
        }
    }
}

// ==================================================================================================== the mixer

/// The mixer: a channel for each deck either side of the master, the crossfader under them, and the headphones'
/// knobs when a headphones output is chosen.
struct DeckMixer: View {
    @EnvironmentObject var live: DeckLive

    var body: some View {
        let s = live.state
        GeometryReader { g in
            let knob = min(max((g.size.width - 20 - 46) / 2 / 2 - 10, 26), 40)
            VStack(spacing: 6) {
                HStack(spacing: 0) {
                    MixerStrip(i: 0, knob: knob)
                    VStack(spacing: 6) {
                        DeckKnob(value: s.d("master"), bipolar: false, label: "MASTER", cid: "mix.master", size: 28,
                                 onChange: { DeckModel.shared.set("mix.master", $0) }, onReset: { DeckModel.shared.set("mix.master", 0.85) })
                        HStack(spacing: 2) {
                            DeckMeter(level: s.d("vuL")).frame(width: 7)
                            DeckMeter(level: s.d("vuR")).frame(width: 7)
                        }
                    }
                    .frame(width: 46)
                    MixerStrip(i: 1, knob: knob)
                }
                HStack(spacing: 8) {
                    DeckTag(i: 0)
                    DeckSlider(value: (s.d("crossfader") + 1) / 2, cid: "mix.xfader", color: G.text, vertical: false, center: true,
                               onChange: { DeckModel.shared.set("mix.xfader", $0 * 2 - 1) },
                               onReset: { DeckModel.shared.set("mix.xfader", 0) })
                        .frame(height: 32)
                        .overlay(alignment: .top) { KeyHint(cid: "mix.xfader").offset(y: -10) }
                    DeckTag(i: 1)
                }
                if s.b("headphones") {
                    HStack(spacing: 14) {
                        DeckKnob(value: s.d("cueMix"), bipolar: false, label: "CUE/MST", cid: "mix.cueMix", size: 26,
                                 onChange: { DeckModel.shared.set("mix.cueMix", $0) }, onReset: { DeckModel.shared.set("mix.cueMix", 0.5) })
                        DeckKnob(value: s.d("phones"), bipolar: false, label: "PHONES", cid: "mix.phones", size: 26,
                                 onChange: { DeckModel.shared.set("mix.phones", $0) }, onReset: { DeckModel.shared.set("mix.phones", 0.85) })
                    }
                }
            }
            .padding(10)
            .frame(width: g.size.width, height: g.size.height)
        }
        .glassCard(RoundedRectangle(cornerRadius: 14, style: .continuous))
    }
}

/// One channel: trim, high, mid and low (all the way left kills it), the filter, headphone cue and the fader with
/// its meter.
struct MixerStrip: View {
    @EnvironmentObject var live: DeckLive
    let i: Int
    let knob: CGFloat

    var body: some View {
        let d = live.deck(i)
        let n = DJ.name(i)
        let m = DeckModel.shared
        VStack(spacing: 4) {
            HStack(spacing: 6) {
                DeckKnob(value: (d.d("trim") / 12 + 1) / 2, label: "TRIM", cid: "\(n).trim", size: knob,
                         onChange: { m.set("\(n).trim", ($0 * 2 - 1) * 12) }, onReset: { m.set("\(n).trim", 0) })
                DeckKnob(value: (d.d("eqHi") + 1) / 2, label: "HI", cid: "\(n).eqHi", size: knob,
                         onChange: { m.set("\(n).eqHi", $0 * 2 - 1) }, onReset: { m.set("\(n).eqHi", 0) })
            }
            HStack(spacing: 6) {
                DeckKnob(value: (d.d("eqMid") + 1) / 2, label: "MID", cid: "\(n).eqMid", size: knob,
                         onChange: { m.set("\(n).eqMid", $0 * 2 - 1) }, onReset: { m.set("\(n).eqMid", 0) })
                DeckKnob(value: (d.d("eqLo") + 1) / 2, label: "LOW", cid: "\(n).eqLo", size: knob,
                         onChange: { m.set("\(n).eqLo", $0 * 2 - 1) }, onReset: { m.set("\(n).eqLo", 0) })
            }
            HStack(spacing: 6) {
                DeckKnob(value: (d.d("filter") + 1) / 2, label: "FILTER", cid: "\(n).filter", size: knob, color: DJ.color(i),
                         onChange: { m.set("\(n).filter", $0 * 2 - 1) }, onReset: { m.set("\(n).filter", 0) })
                DjButton(label: "CUE", cid: "\(n).pfl", lit: d.b("pfl"), color: DJ.yellow, height: 26).frame(width: 44)
            }
            HStack(spacing: 4) {
                if i == 1 { fader(d, n) }
                DeckMeter(level: d.d("vu")).frame(width: 6)
                if i == 0 { fader(d, n) }
            }
            .padding(.top, 6)
        }
        .frame(maxWidth: .infinity)
    }

    private func fader(_ d: JSON, _ n: String) -> some View {
        DeckSlider(value: d.d("fader"), cid: "\(n).fader", color: DJ.color(i),
                   onChange: { DeckModel.shared.set("\(n).fader", $0) }, onReset: { DeckModel.shared.set("\(n).fader", 1) })
            .frame(width: 34)
    }
}

// ==================================================================================================== the song list

/// The song list under the decks: ready-made Sets, the DJ list (songs sent from their menu) and all songs.
struct DeckBrowser: View {
    @ObservedObject private var model = DeckModel.shared

    var body: some View {
        let b = model.browse
        let items = b.a("items")
        let sets = b.s("tab") == "sets"
        VStack(spacing: 0) {
            HStack(spacing: 8) {
                ForEach(Array(b.a("tabs").enumerated()), id: \.offset) { _, t in
                    let on = b.s("tab") == t.id
                    Button { model.ask(["tab": t.id]) } label: {
                        Text(t.s("title")).font(.system(size: 13, weight: .semibold)).lineLimit(1)
                            .foregroundStyle(on ? G.onAccent : G.dim)
                            .padding(.horizontal, 12).padding(.vertical, 5)
                            .background(Capsule().fill(on ? G.accent : Color.clear))
                    }
                    .buttonStyle(PressStyle())
                }
                if sets {
                    ScrollView(.horizontal, showsIndicators: false) {
                        HStack(spacing: 6) {
                            ForEach(Array(b.a("styles").enumerated()), id: \.offset) { _, st in
                                let on = st.id == b.s("style")
                                Button { model.ask(["style": st.id]) } label: {
                                    Text(st.s("text")).font(.system(size: 12, weight: .semibold)).lineLimit(1)
                                        .foregroundStyle(on ? Color.black : G.text)
                                        .padding(.horizontal, 11).padding(.vertical, 5)
                                        .background(Capsule().fill(on ? Color.white : DJ.key))
                                }
                                .buttonStyle(PressStyle())
                            }
                        }
                    }
                } else {
                    HStack(spacing: 6) {
                        Image(systemName: "magnifyingglass").font(.system(size: 12)).foregroundStyle(G.dim)
                        TextField("", text: $model.query, prompt: Text("Search songs").foregroundColor(G.dim.opacity(0.7)))
                            .textFieldStyle(.plain).font(.system(size: 13)).foregroundStyle(G.text)
                            .onChange(of: model.query) { old, new in if old != new { model.search(new) } }
                        if !model.query.isEmpty {
                            Button { model.query = "" } label: {
                                Image(systemName: "xmark.circle.fill").font(.system(size: 13)).foregroundStyle(G.dim)
                            }
                            .buttonStyle(PressStyle())
                            .help("Clear")
                        }
                    }
                    .padding(.horizontal, 12).padding(.vertical, 6)
                    .background(Capsule().fill(DJ.key))
                }
            }
            .padding(.horizontal, 8).padding(.vertical, 6)
            if sets && !b.s("style").isEmpty {
                HStack(spacing: 4) {
                    Text(b.s("tip")).font(.system(size: 12)).foregroundStyle(G.dim).lineLimit(2)
                        .frame(maxWidth: .infinity, alignment: .leading)
                    SmallAction(text: "New set") { model.ask(["newSet": true]) }
                    SmallAction(text: "Use its settings") { model.useSetSettings() }
                    SmallAction(text: "Add to DJ list") { model.queueSet() }
                }
                .padding(.horizontal, 14).padding(.vertical, 2)
            }
            if items.isEmpty && !b.isEmpty {
                Text(b.s("empty")).font(.system(size: 13)).foregroundStyle(G.dim)
                    .frame(maxWidth: .infinity, alignment: .leading).padding(16)
            }
            ScrollViewReader { proxy in
                ScrollView {
                    LazyVStack(spacing: 0) {
                        ForEach(Array(items.enumerated()), id: \.offset) { idx, row in
                            BrowserRow(index: idx, row: row, numbered: sets, selected: idx == b.i("selected")).id(idx)
                        }
                    }
                }
                .onChange(of: b.i("selected")) { _, sel in
                    withAnimation(.easeOut(duration: 0.2)) { proxy.scrollTo(max(0, sel - 2), anchor: .top) }
                }
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .glassCard(RoundedRectangle(cornerRadius: 14, style: .continuous))
    }
}

struct SmallAction: View {
    let text: String
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            Text(text).font(.system(size: 12, weight: .semibold)).foregroundStyle(G.accent).lineLimit(1)
                .padding(.horizontal, 10).padding(.vertical, 5)
                .contentShape(Capsule())
        }
        .buttonStyle(PressStyle())
        .hoverGlow()
    }
}

/// One song in the list: its place in a set, cover, title (in a deck's colour while it's on that deck), artist, how
/// hard it hits (in a set), tempo, length, and A and B to load it.
struct BrowserRow: View {
    let index: Int
    let row: JSON
    let numbered: Bool
    let selected: Bool

    var body: some View {
        let song = row.o("song")
        let onDeck = row["onDeck"] == nil ? -1 : row.i("onDeck")
        HStack(spacing: 0) {
            if numbered {
                Text("\(index + 1)").font(.system(size: 12)).foregroundStyle(G.dim.opacity(0.7))
                    .frame(width: 24, alignment: .trailing)
            }
            MusicCover(url: song.image, size: 34, corner: 4).padding(.leading, 6)
            VStack(alignment: .leading, spacing: 1) {
                Text(song.s("name")).font(.system(size: 13)).foregroundStyle(onDeck >= 0 ? DJ.color(onDeck) : G.text).lineLimit(1)
                Text(song.artistLine).font(.system(size: 11)).foregroundStyle(G.dim).lineLimit(1)
            }
            .padding(.leading, 10)
            .frame(maxWidth: .infinity, alignment: .leading)
            if let energy = num(row["energy"]) {
                // How hard it hits (the set builds up from one song to the next).
                ZStack(alignment: .leading) {
                    Capsule().fill(Color(hex: "#262A36"))
                    Capsule().fill(DJ.mid).frame(width: 44 * min(1, max(0.05, energy)))
                }
                .frame(width: 44, height: 5)
                .padding(.trailing, 8)
            }
            Text(num(row["bpm"]).map { String(Int($0)) } ?? "").font(.system(size: 12, design: .monospaced)).foregroundStyle(G.dim)
                .frame(width: 36, alignment: .trailing)
            Text(clock(song.i("runtimeMs"))).font(.system(size: 12, design: .monospaced)).foregroundStyle(G.dim)
                .frame(width: 50, alignment: .trailing)
            ForEach(0..<2, id: \.self) { deck in
                Button {
                    DeckModel.shared.ask(["select": index])
                    DeckModel.shared.load(deck, song)
                } label: {
                    Text(DJ.name(deck)).font(.system(size: 12, weight: .heavy)).foregroundStyle(.black)
                        .padding(.horizontal, 10).padding(.vertical, 4)
                        .background(RoundedRectangle(cornerRadius: 5).fill(DJ.color(deck)))
                }
                .buttonStyle(PressStyle())
                .padding(.leading, deck == 0 ? 12 : 4)
                .help("Load on deck \(DJ.name(deck))")
            }
        }
        .padding(.horizontal, 10).padding(.vertical, 4)
        .background(selected ? G.accent.opacity(0.14) : Color.clear)
        .contentShape(Rectangle())
        .onTapGesture { DeckModel.shared.ask(["select": index]) }
    }
}

// ==================================================================================================== cards

/// A card over the deck, the deck dimmed behind it.
struct DeckCard<Content: View>: View {
    let title: String
    let close: String
    let onClose: () -> Void
    @ViewBuilder var content: () -> Content

    var body: some View {
        ZStack {
            Color.black.opacity(0.5).ignoresSafeArea().onTapGesture(perform: onClose)
            VStack(alignment: .leading, spacing: 12) {
                Text(title).font(.titleLarge).foregroundStyle(G.text)
                ScrollView { VStack(alignment: .leading, spacing: 10) { content() }.frame(maxWidth: .infinity, alignment: .leading) }
                HStack {
                    Spacer()
                    Button(action: onClose) {
                        Text(close).font(.labelLarge).foregroundStyle(G.onAccent)
                            .padding(.horizontal, 18).padding(.vertical, 8)
                            .background(Capsule().fill(G.accent))
                    }
                    .buttonStyle(PressStyle())
                }
            }
            .padding(22)
            .frame(width: 520)
            .frame(maxHeight: 560)
            .floatingGlass(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous), tint: 0.55)
        }
        .transition(.opacity)
    }
}

/// The keys card: every key, left hand deck A, right hand deck B.
struct KeysCard: View {
    @ObservedObject private var model = DeckModel.shared

    var body: some View {
        DeckCard(title: "Keyboard", close: "Close", onClose: { model.showKeys = false }) {
            Text("Left hand plays deck A, right hand deck B. The keys are also printed on the buttons.")
                .font(.system(size: 13)).foregroundStyle(G.dim)
            ForEach(Array(model.help.enumerated()), id: \.offset) { _, row in
                HStack(alignment: .top, spacing: 12) {
                    Text(row.first ?? "").font(.system(size: 12, weight: .bold, design: .monospaced)).foregroundStyle(G.text)
                        .frame(width: 150, alignment: .leading)
                    Text(row.count > 1 ? row[1] : "").font(.system(size: 13)).foregroundStyle(G.text)
                        .frame(maxWidth: .infinity, alignment: .leading)
                }
            }
        }
    }
}

/// The DJ Deck's settings: where it plays, the headphones for cueing, and the controller.
struct DeckSettingsCard: View {
    @EnvironmentObject var live: DeckLive
    @ObservedObject private var model = DeckModel.shared

    var body: some View {
        let midi = live.midi
        let devices = midi["devices"] as? [String] ?? []
        let outs = model.outputs.a("outputs")
        let cue = model.outputs.s("cueDevice")
        let cueName = outs.first { $0.id == cue }?.s("name") ?? "None"
        DeckCard(title: "DJ Deck", close: "Done", onClose: { model.showSettings = false }) {
            Text("Sound output").font(.system(size: 14, weight: .bold)).foregroundStyle(G.text)
            Text((live.state.s("output").isEmpty ? "The music's output" : live.state.s("output")) + ": the decks play where your music does.")
                .font(.system(size: 12)).foregroundStyle(G.dim)
            Text("Headphones (for cueing)").font(.system(size: 14, weight: .bold)).foregroundStyle(G.text).padding(.top, 6)
            Text("A second sound device for your headphones: the CUE buttons send a deck there before the crowd hears it.")
                .font(.system(size: 12)).foregroundStyle(G.dim)
            Menu(cueName) {
                Button("None") { model.setHeadphones("") }
                ForEach(Array(outs.enumerated()), id: \.offset) { _, o in
                    Button(o.s("name")) { model.setHeadphones(o.id) }
                }
            }
            .menuStyle(.button)
            .buttonStyle(.borderless)
            .fixedSize()
            Text("Controller").font(.system(size: 14, weight: .bold)).foregroundStyle(G.text).padding(.top, 6)
            Text(devices.isEmpty
                 ? "No DJ controller found. Plug one in over USB (Pioneer DDJ-400 and DDJ-FLX4 work straight away; others with Learn)."
                 : "Connected: " + devices.joined(separator: ", ") + "\nMapping: " + midi.s("mapping"))
                .font(.system(size: 12)).foregroundStyle(G.dim)
            HStack(spacing: 4) {
                SmallAction(text: "Use DDJ-400/FLX4 mapping") { model.preset("pioneer400") }
                SmallAction(text: "Undo learned") { model.preset("clear") }
            }
            Text("Controller messages").font(.system(size: 13, weight: .bold)).foregroundStyle(G.text)
            let monitor = midi["monitor"] as? [String] ?? []
            if monitor.isEmpty {
                Text("Move something on the controller to see it here.").font(.system(size: 11)).foregroundStyle(G.dim.opacity(0.7))
            }
            ForEach(Array(monitor.reversed().enumerated()), id: \.offset) { _, line in
                Text(line).font(.system(size: 11, design: .monospaced)).foregroundStyle(G.dim).lineLimit(1)
            }
        }
    }
}
