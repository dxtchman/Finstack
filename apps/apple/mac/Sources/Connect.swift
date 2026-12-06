import CFinstack
import Foundation
import SwiftUI

extension G {
    /// Playing on another device (the accent is white).
    static let connect = Color(hex: "#3DC1F2")
}

/// Connect: the user's other devices (connect.devices), what plays on them, controlling them, and moving playback
/// between them and this Mac. The core does the work (docs/core-commands.md, "Connect"); this keeps what it said.
@MainActor
final class ConnectModel: ObservableObject {
    static let shared = ConnectModel()

    @Published private(set) var devices: [JSON] = []
    @Published private(set) var sheetOpen = false
    /// The device being switched to or from: its card shows a spinner.
    @Published private(set) var busy: String?
    /// Why the last thing asked of a device didn't work, shown in the sheet.
    @Published var error: String?
    private(set) var devicesAt = Date()
    private var shownElsewhere: String?

    var others: [JSON] { devices.filter { !$0.b("self") } }

    func key(_ d: JSON) -> String { d.s("accountId") + d.s("id") }

    /// This Mac takes commands from other devices, and their list stays fresh.
    func start() {
        Task {
            _ = try? await Core.shared.call("connect.listen", ["on": true])
            _ = try? await Core.shared.call("connect.watch", ["on": true])
            if let r = try? await Core.shared.obj("connect.devices") { show(r) }
        }
    }

    func show(_ list: JSON) {
        devices = list.a("devices")
        devicesAt = Date()
        if !AppModel.shared.playing, let d = others.first(where: { $0.b("playing") && !$0.o("item").isEmpty }) { shownElsewhere = key(d) }
    }

    /// What plays on another device while nothing plays here: the mini player shows it. Paused there from here, it
    /// stays (so it can be started again) until something plays here.
    func elsewhere(playingHere: Bool) -> JSON? {
        if playingHere {
            shownElsewhere = nil
            return nil
        }
        if let d = others.first(where: { $0.b("playing") && !$0.o("item").isEmpty }) { return d }
        return others.first { !$0.o("item").isEmpty && key($0) == shownElsewhere }
    }

    /// Where a device is in its song now (moving on by itself while it plays).
    func position(_ d: JSON) -> Double {
        let pos = d.d("positionMs") + (d.b("playing") ? Date().timeIntervalSince(devicesAt) * 1000 : 0)
        let duration = d.d("durationMs")
        return duration > 0 ? min(pos, duration) : pos
    }

    func openSheet() {
        error = nil
        withAnimation(.spring(response: 0.4, dampingFraction: 0.86)) { sheetOpen = true }
        Task {
            _ = try? await Core.shared.call("connect.watch", ["on": true, "fast": true])
            if let r = try? await Core.shared.obj("connect.devices", ["refresh": true]) { show(r) }
        }
    }

    func closeSheet() {
        withAnimation(.spring(response: 0.35, dampingFraction: 0.9)) { sheetOpen = false }
        Task { _ = try? await Core.shared.call("connect.watch", ["on": true, "fast": false]) }
    }

    func control(_ d: JSON, _ command: String) {
        Task {
            do {
                _ = try await Core.shared.call("connect.control", ["accountId": d.s("accountId"), "sessionId": d.s("id"), "command": command])
            } catch {
                fail(error.localizedDescription)
            }
        }
    }

    /// Takes what d plays: here, from the same spot, with its queue; it stops there.
    func playHere(_ d: JSON) {
        guard busy == nil else { return }
        busy = key(d)
        Task {
            defer { busy = nil }
            do {
                let r = try await Core.shared.obj("connect.playHere", ["accountId": d.s("accountId"), "sessionId": d.s("id")])
                closeSheet()
                let v = r.o("video")
                if !v.isEmpty {
                    var item = v.o("item")
                    item["id"] = v.s("itemId")
                    item["accountId"] = v.s("accountId")
                    item["userData"] = ["positionMs": v.i("positionMs")]
                    AppModel.shared.playVideo(item, fromStart: false)
                } else if r["playing"] != nil {
                    AppModel.shared.music = r
                }
                if !r.b("stoppedThere") { AppModel.shared.say("Playing here. \(d.s("name")) can't be stopped from here: pause it there.") }
            } catch {
                fail(error.localizedDescription)
            }
        }
    }

    /// Sends what plays here to d, from the same spot; it pauses here.
    func playThere(_ d: JSON) {
        guard busy == nil else { return }
        busy = key(d)
        Task {
            defer { busy = nil }
            do {
                _ = try await Core.shared.obj("connect.playThere", ["accountId": d.s("accountId"), "sessionId": d.s("id")])
                closeSheet()
                if let s = try? await Core.shared.obj("music.state") { AppModel.shared.music = s }
            } catch {
                fail(error.localizedDescription)
            }
        }
    }

    // In the sheet while it's open, else the note at the top.
    private func fail(_ message: String) {
        if sheetOpen { error = message } else { AppModel.shared.say(message) }
    }
}

/// A device's icon, from what sort of device it seems to be.
func deviceIcon(_ kind: String) -> String {
    switch kind {
    case "phone": return "iphone"
    case "tablet": return "ipad"
    case "tv": return "tv"
    case "browser": return "globe"
    default: return "laptopcomputer"
    }
}

// ---------------------------------------------------------------- the mini player, playing elsewhere

/// The mini player while another device plays and this Mac doesn't: its song, "Playing on <device>", and its
/// controls when it takes them. Click for the devices.
struct RemoteMiniPlayer: View {
    @EnvironmentObject var model: AppModel
    @ObservedObject var connect = ConnectModel.shared
    let device: JSON
    @State private var hovering = false

    var body: some View {
        let song = device.o("item")
        let h = model.barCompact ? G.barHeightCompact : G.barHeight
        let name = device.s("name")
        HStack(spacing: 0) {
            MusicCover(url: song.image, size: h - 12, round: true)
            VStack(alignment: .leading, spacing: 1) {
                Text(song.s("name")).font(.bodyMedium).fontWeight(.semibold).foregroundStyle(G.text).lineLimit(1)
                HStack(spacing: 4) {
                    Image(systemName: "hifispeaker.fill").font(.system(size: 10, weight: .semibold))
                    Text("Playing on \(name)").font(.bodySmall).lineLimit(1)
                }
                .foregroundStyle(G.connect)
            }
            .padding(.horizontal, 12)
            .frame(maxWidth: .infinity, alignment: .leading)
            if device.b("canControl") {
                let playing = device.b("playing")
                MiniButton(icon: playing ? "pause.fill" : "play.fill", label: playing ? "Pause on \(name)" : "Play on \(name)") {
                    connect.control(device, playing ? "pause" : "resume")
                }
                MiniButton(icon: "forward.fill", label: "Next on \(name)") { connect.control(device, "next") }
            } else {
                MiniButton(icon: "laptopcomputer", label: "Play here") { connect.playHere(device) }
            }
        }
        .padding(.leading, 7).padding(.trailing, 6).padding(.vertical, 6)
        .frame(height: h)
        .overlay(alignment: .bottom) {
            TimelineView(.periodic(from: .now, by: 0.5)) { _ in
                let d = device.d("durationMs")
                let f = d > 0 ? min(1, max(0, connect.position(device) / d)) : 0
                GeometryReader { g in
                    ZStack(alignment: .leading) {
                        Capsule().fill(G.text.opacity(0.12))
                        Capsule().fill(G.connect).frame(width: g.size.width * f)
                    }
                }
                .frame(height: 2)
            }
            .allowsHitTesting(false)
            .padding(.horizontal, 28).padding(.bottom, 3)
        }
        .floatingGlass(Capsule())
        .brightness(hovering ? 0.03 : 0)
        .scaleEffect(hovering ? 1.012 : 1)
        .animation(G.hover, value: hovering)
        .onHover { hovering = $0 }
        .onTapGesture { connect.openSheet() }
        .help("Devices")
    }
}

// ---------------------------------------------------------------- Now playing's devices button

/// Now playing's devices button: round floating glass like its neighbours; lit while another device plays.
struct DevicesButton: View {
    @ObservedObject var connect = ConnectModel.shared

    var body: some View {
        let active = connect.others.contains { $0.b("playing") }
        FloatingIcon(icon: "laptopcomputer.and.iphone", size: 42, iconSize: 16, tint: active ? G.connect : .white, label: "Devices") {
            connect.openSheet()
        }
    }
}

// ---------------------------------------------------------------- the devices sheet

/// The devices sheet over the window when something opened it.
struct DevicesSheetHost: View {
    @ObservedObject var connect = ConnectModel.shared

    var body: some View {
        if connect.sheetOpen {
            ZStack(alignment: .bottom) {
                Color.black.opacity(0.35).ignoresSafeArea()
                    .onTapGesture { connect.closeSheet() }
                DevicesSheet()
                    .frame(width: 520)
                    .frame(maxHeight: 640)
                    .floatingGlass(RoundedRectangle(cornerRadius: 30, style: .continuous), tint: 0.55)
                    .padding(.bottom, 24)
                    .transition(.move(edge: .bottom).combined(with: .opacity))
            }
            .onExitCommand { connect.closeSheet() }
        }
    }
}

/// The devices: this Mac first, then the others with what each plays. Click one to take what it plays here, or to
/// send what plays here there; the ones that take commands have their own controls.
struct DevicesSheet: View {
    @EnvironmentObject var model: AppModel
    @ObservedObject var connect = ConnectModel.shared

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            Capsule().fill(Color.white.opacity(0.25)).frame(width: 38, height: 4).frame(maxWidth: .infinity)
            Text("Devices").font(.titleLarge).foregroundStyle(G.text)
            ScrollView {
                VStack(spacing: 8) {
                    thisMac
                    if connect.others.isEmpty {
                        Text("No other devices right now. Finstack, Jellyfin and other apps signed in to your server show up here while they're open.")
                            .font(.bodyMedium).foregroundStyle(G.dim).fixedSize(horizontal: false, vertical: true)
                            .frame(maxWidth: .infinity, alignment: .leading).padding(.vertical, 10)
                    }
                    ForEach(Array(connect.others.enumerated()), id: \.offset) { _, d in
                        DeviceCardView(device: d)
                    }
                }
            }
            .scrollIndicators(.never)
            .fixedSize(horizontal: false, vertical: true)
            if let error = connect.error {
                Text(error).font(.bodyMedium).foregroundStyle(G.text)
                    .padding(.horizontal, 14).padding(.vertical, 10)
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .background(RoundedRectangle(cornerRadius: 14).fill(G.error.opacity(0.2)))
            }
        }
        .padding(20)
    }

    private var thisMac: some View {
        let song = model.song
        let elsewhere = connect.elsewhere(playingHere: model.playing)
        let line: String
        if let song, model.playing {
            line = "\(song.s("name"))  ·  \(song.artistLine)"
        } else if let song {
            line = "Paused  ·  \(song.s("name"))"
        } else {
            line = "Nothing playing"
        }
        return DeviceCard(icon: "laptopcomputer", title: "This Mac", subtitle: line, cover: song?.image, current: model.playing,
                          busy: elsewhere.map { connect.busy == connect.key($0) } ?? false,
                          action: elsewhere == nil ? nil : "Play here") {
            if let elsewhere { connect.playHere(elsewhere) }
        }
    }
}

/// Another device: what it plays, its controls when it takes them, and moving playback to or from it.
struct DeviceCardView: View {
    @EnvironmentObject var model: AppModel
    @ObservedObject var connect = ConnectModel.shared
    let device: JSON

    var body: some View {
        let song = device.o("item")
        let playing = device.b("playing")
        let here = model.song
        let canSend = song.isEmpty && device.b("canPlay") && here != nil && here?.b("local") != true && here?.b("radio") != true &&
            here?.s("accountId") == device.s("accountId")
        let subtitle: String
        if !song.isEmpty {
            subtitle = (playing ? "" : "Paused  ·  ") + song.s("name") + (playing && !song.artistLine.isEmpty ? "  ·  \(song.artistLine)" : "")
        } else {
            subtitle = device.b("canPlay") ? "Ready to play" : device.s("client")
        }
        let client = device.s("client")
        let action: String? = !song.isEmpty ? "Play here" : (canSend ? "Play there" : nil)
        DeviceCard(icon: deviceIcon(device.s("kind")), title: device.s("name").isEmpty ? client : device.s("name"),
                   note: client.lowercased() == "finstack" ? nil : client, subtitle: subtitle,
                   cover: song.isEmpty ? nil : song.image, current: playing, busy: connect.busy == connect.key(device),
                   action: action) {
            if !song.isEmpty { connect.playHere(device) } else if canSend { connect.playThere(device) }
        } extra: {
            if !song.isEmpty && device.b("canControl") {
                controls(playing: playing)
            } else if !song.isEmpty {
                Text("This app can't be controlled from here; Play here still brings it over.")
                    .font(.labelSmall).foregroundStyle(G.dim).frame(maxWidth: .infinity, alignment: .leading)
            }
        }
    }

    private func controls(playing: Bool) -> some View {
        TimelineView(.periodic(from: .now, by: 1)) { _ in
            let duration = device.d("durationMs")
            let position = connect.position(device)
            VStack(spacing: 4) {
                GeometryReader { g in
                    ZStack(alignment: .leading) {
                        Capsule().fill(G.text.opacity(0.12))
                        Capsule().fill(G.connect).frame(width: duration > 0 ? g.size.width * min(1, position / duration) : 0)
                    }
                }
                .frame(height: 3)
                HStack {
                    Text(clock(Int(position))).font(.labelSmall).foregroundStyle(G.dim)
                    Spacer()
                    MiniButton(icon: "backward.fill", label: "Previous") { connect.control(device, "previous") }
                    MiniButton(icon: playing ? "pause.fill" : "play.fill", label: playing ? "Pause" : "Play") {
                        connect.control(device, playing ? "pause" : "resume")
                    }
                    MiniButton(icon: "forward.fill", label: "Next") { connect.control(device, "next") }
                    Spacer()
                    Text(clock(Int(duration))).font(.labelSmall).foregroundStyle(G.dim)
                }
            }
        }
        .padding(.top, 6)
    }
}

/// A device in the sheet: a glass card with its icon, name, what it plays and a cover; a pill for what a click does.
struct DeviceCard<Extra: View>: View {
    let icon: String
    let title: String
    var note: String?
    let subtitle: String
    let cover: URL?
    let current: Bool
    let busy: Bool
    let action: String?
    let onAction: () -> Void
    @ViewBuilder var extra: () -> Extra
    @State private var hovering = false

    init(icon: String, title: String, note: String? = nil, subtitle: String, cover: URL?, current: Bool, busy: Bool,
         action: String?, onAction: @escaping () -> Void, @ViewBuilder extra: @escaping () -> Extra) {
        self.icon = icon
        self.title = title
        self.note = note
        self.subtitle = subtitle
        self.cover = cover
        self.current = current
        self.busy = busy
        self.action = action
        self.onAction = onAction
        self.extra = extra
    }

    var body: some View {
        VStack(spacing: 0) {
            HStack(spacing: 12) {
                Image(systemName: icon).font(.system(size: 17, weight: .semibold))
                    .foregroundStyle(current ? G.connect : G.text)
                    .frame(width: 40, height: 40)
                    .background(Circle().fill(current ? G.connect.opacity(0.22) : Color.white.opacity(0.08)))
                VStack(alignment: .leading, spacing: 2) {
                    HStack(spacing: 8) {
                        Text(title).font(.bodyLarge).fontWeight(.semibold).foregroundStyle(current ? G.connect : G.text).lineLimit(1)
                        if let note { Text(note).font(.labelSmall).foregroundStyle(G.dim).lineLimit(1) }
                    }
                    Text(subtitle).font(.bodySmall).foregroundStyle(G.dim).lineLimit(1)
                }
                .frame(maxWidth: .infinity, alignment: .leading)
                if let cover { MusicCover(url: cover, size: 42, corner: 10) }
                if busy {
                    ProgressView().controlSize(.small).tint(G.connect).frame(width: 40)
                } else if let action {
                    GlassPill(text: action, height: 34, action: onAction)
                }
            }
            extra()
        }
        .padding(.horizontal, 14).padding(.vertical, 12)
        .glassCard(RoundedRectangle(cornerRadius: 20, style: .continuous), fill: hovering && action != nil ? 0.11 : 0.07)
        .onHover { hovering = $0 }
        .onTapGesture { if action != nil && !busy { onAction() } }
    }
}

extension DeviceCard where Extra == EmptyView {
    init(icon: String, title: String, note: String? = nil, subtitle: String, cover: URL?, current: Bool, busy: Bool,
         action: String?, onAction: @escaping () -> Void) {
        self.init(icon: icon, title: title, note: note, subtitle: subtitle, cover: cover, current: current, busy: busy,
                  action: action, onAction: onAction, extra: { EmptyView() })
    }
}

// ---------------------------------------------------------------- the core's WebSockets

/// One of the core's WebSockets (remote control), through URLSession, so the system's certificates apply as for
/// requests. What happens on it goes to the core until it's closed; once close() returns nothing more is told.
final class SocketConn: NSObject, URLSessionWebSocketDelegate, @unchecked Sendable {
    private let socket: OpaquePointer
    private let lock = NSLock()
    private var closed = false
    private var session: URLSession?
    private var task: URLSessionWebSocketTask?

    init(socket: OpaquePointer) {
        self.socket = socket
    }

    func start(_ url: URL, headers: String) {
        var request = URLRequest(url: url, timeoutInterval: 10)
        for line in headers.split(separator: "\n") {
            guard let colon = line.firstIndex(of: ":") else { continue }
            request.setValue(line[line.index(after: colon)...].trimmingCharacters(in: .whitespaces),
                             forHTTPHeaderField: String(line[..<colon]))
        }
        let session = URLSession(configuration: .default, delegate: self, delegateQueue: nil)
        let task = session.webSocketTask(with: request)
        task.maximumMessageSize = 16 << 20
        lock.lock()
        self.session = session
        self.task = task
        lock.unlock()
        task.resume()
        receive(task)
    }

    private func receive(_ task: URLSessionWebSocketTask) {
        task.receive { [weak self] result in
            guard let self else { return }
            switch result {
            case .success(.string(let text)):
                self.tell(1, text)
                self.receive(task)
            case .success:
                self.receive(task)
            case .failure(let error):
                self.tell(2, error.localizedDescription)
            }
        }
    }

    // 0 opened, 1 a text message, 2 closed (text says why); never again after closed.
    private func tell(_ kind: Int32, _ text: String) {
        lock.lock()
        defer { lock.unlock() }
        guard !closed else { return }
        if kind == 2 { closed = true }
        fs_socket_event(socket, kind, text)
    }

    func urlSession(_ session: URLSession, webSocketTask: URLSessionWebSocketTask, didOpenWithProtocol proto: String?) {
        tell(0, "")
    }

    func urlSession(_ session: URLSession, webSocketTask: URLSessionWebSocketTask,
                    didCloseWith closeCode: URLSessionWebSocketTask.CloseCode, reason: Data?) {
        tell(2, "closed (\(closeCode.rawValue))")
    }

    func urlSession(_ session: URLSession, task: URLSessionTask, didCompleteWithError error: Error?) {
        tell(2, error?.localizedDescription ?? "closed")
    }

    func send(_ text: String) -> Bool {
        lock.lock()
        let task = self.task
        let open = !closed
        lock.unlock()
        guard open, let task, task.state == .running else { return false }
        task.send(.string(text)) { _ in }
        return true
    }

    func close() {
        // Waits for an event being told to finish: after this the core hears nothing more.
        lock.lock()
        closed = true
        let task = self.task
        let session = self.session
        self.task = nil
        self.session = nil
        lock.unlock()
        task?.cancel(with: .normalClosure, reason: nil)
        session?.invalidateAndCancel()
    }
}
