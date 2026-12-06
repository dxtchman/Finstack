import AppKit
import SwiftUI

/// Updates from inside the app. The core asks GitHub for the newest release every few hours, downloads Firefin-mac.zip
/// and checks it against the release's checksums (app.update.*); this shows how that stands and puts the new app in
/// place: the zip is unpacked beside the download, checked to be Firefin (the same bundle id, the version it should
/// be, a signature that holds), and "Restart to update" quits and swaps it in for this app's bundle.
@MainActor
final class UpdateModel: ObservableObject {
    static let shared = UpdateModel()

    /// What the core says: state (idle, checking, downloading, ready, failed), current, latest, available, notes...
    @Published private(set) var status: JSON = [:]
    /// The version unpacked, checked and waiting to be swapped in.
    @Published private(set) var staged = ""
    /// Why one couldn't be made ready here (the folder can't be written to): the card links to the download.
    @Published private(set) var problem = ""
    /// The offer at the top of the window is showing.
    @Published var banner = false

    private var staging = ""
    private var stagedApp: URL?
    private var started = false

    var state: String { status.s("state") }
    /// This app's version (the bundle's, until the core has said).
    var current: String {
        status.s("current").isEmpty ? (Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String ?? "") : status.s("current")
    }
    var latest: String { status.s("latest") }
    var available: Bool { status.b("available") }
    var selfUpdate: Bool { status.b("selfUpdate") }
    var checking: Bool { state == "checking" }
    var downloading: Bool { state == "downloading" }
    /// The new app is unpacked and checked: Restart to update.
    var ready: Bool { selfUpdate && state == "ready" && !staged.isEmpty && staged == latest }
    /// Firefin puts it in place itself, or gives a link to the download.
    var byItself: Bool { selfUpdate && problem.isEmpty }
    var showLink: Bool { available && !byItself && !downloading }
    var showDownload: Bool { available && byItself && (state == "idle" || state == "failed") }
    var auto: Bool { (status["auto"] as? NSNumber)?.boolValue ?? true }

    /// The line under the version: how things stand, in words.
    var line: String {
        let size = Self.megabytes(status.d("size"))
        if status.b("development") {
            return "A development build: it doesn't update itself." + (latest.isEmpty ? "" : " The newest release is \(latest).")
        }
        if checking { return "Checking…" }
        if downloading { return "Downloading Firefin \(latest)\(size): \(status.i("percent")) %" }
        if state == "failed" { return status.s("error").isEmpty ? "Something went wrong" : status.s("error") }
        if available && !problem.isEmpty { return "Firefin \(latest) is out. \(problem)." }
        if ready { return "Firefin \(latest) is ready. Restart to finish updating." }
        if state == "ready" && selfUpdate { return "Getting Firefin \(latest) ready…" }
        if available && !selfUpdate { return "Firefin \(latest) is out\(size). \(status.s("why"))." }
        if available { return "Firefin \(latest) is out\(size)." }
        if !latest.isEmpty {
            let at = status.d("checkedAt")
            return "Up to date" + (at > 0 ? "  ·  checked " + Date(timeIntervalSince1970: at).formatted(date: .abbreviated, time: .shortened) : "")
        }
        return ""
    }

    static func megabytes(_ bytes: Double) -> String {
        bytes > 0 ? " (\(max(1, Int((bytes / 1_048_576).rounded()))) MB)" : ""
    }

    /// The app is up: the core is told whether this copy can replace itself, and checks by itself from here.
    func start() {
        guard !started else { return }
        started = true
        let (can, why) = Self.canReplace()
        Task {
            let s: JSON
            do {
                s = try await Core.shared.obj("app.update.start", ["selfUpdate": can, "why": why])
            } catch {
                AppModel.shared.tell("Couldn't start looking for updates: \(error.localizedDescription)")
                return
            }
            // The first start on a newer version: the update went in.
            if !s.s("updatedTo").isEmpty { AppModel.shared.tell("Updated to Firefin \(s.s("updatedTo"))") }
            show(s)
        }
    }

    func show(_ s: JSON) {
        status = s
        let file = s.s("file")
        if selfUpdate, state == "ready", !file.isEmpty, staged != latest, staging != latest, problem.isEmpty {
            stage(file: file, version: latest)
        }
        offer()
    }

    /// Offered once a version (the core remembers which): when it can be restarted into, or, where Firefin can't
    /// replace itself, when it's out.
    private func offer() {
        guard status.b("offer"), !banner else { return }
        if selfUpdate && !ready && problem.isEmpty { return }
        withAnimation(.spring(response: 0.35, dampingFraction: 0.8)) { banner = true }
        Task { _ = try? await Core.shared.call("app.update.offered") }
    }

    func check() { command("app.update.check") }
    func download() { command("app.update.download") }

    private func command(_ method: String) {
        Task {
            do {
                show(try await Core.shared.obj(method))
            } catch {
                AppModel.shared.say(error.localizedDescription)
                if let s = try? await Core.shared.obj("app.update.status") { show(s) }
            }
        }
    }

    func setAuto(_ on: Bool) {
        Task {
            _ = try? await Core.shared.call("settings.set", ["key": "updates.auto", "value": on])
            if let s = try? await Core.shared.obj("app.update.status") { show(s) }
        }
    }

    /// The release's page on GitHub, in the browser.
    func openPage() {
        let page = status.s("page").isEmpty ? "https://github.com/dxtchman/Firefin/releases/latest" : status.s("page")
        if let url = URL(string: page) { NSWorkspace.shared.open(url) }
    }

    // ---------------------------------------------------------------- putting it in place

    /// Whether this app's bundle can be swapped for a new one, and what to say when it can't.
    nonisolated static func canReplace() -> (Bool, String) {
        let bundle = Bundle.main.bundleURL
        let fm = FileManager.default
        if bundle.pathExtension != "app" {
            return (false, "Firefin isn't running from its app, so it can't replace itself")
        }
        // Opened straight from the download, macOS runs a hidden read-only copy.
        if bundle.path.contains("/AppTranslocation/") {
            return (false, "Move Firefin to the Applications folder so it can update itself")
        }
        let folder = bundle.deletingLastPathComponent()
        if !fm.isWritableFile(atPath: folder.path) || !fm.isWritableFile(atPath: bundle.path) {
            return (false, "Firefin can't write to \(folder.path), where the app is")
        }
        return (true, "")
    }

    private enum Staged: Sendable {
        case ready(String)      // the unpacked app's path
        case unusable(String)   // the download isn't what it should be
        case failed(String)     // it couldn't be unpacked here
    }

    private func stage(file: String, version: String) {
        staging = version
        let bundleId = Bundle.main.bundleIdentifier ?? "com.andy.firefin"
        Task {
            let result = await Task.detached(priority: .utility) {
                UpdateModel.unpack(zip: file, version: version, bundleId: bundleId)
            }.value
            staging = ""
            switch result {
            case .ready(let path):
                stagedApp = URL(fileURLWithPath: path)
                staged = version
                offer()
            case .unusable(let why):
                // The core throws the download away and says so.
                if let s = try? await Core.shared.obj("app.update.discard", ["why": why]) { show(s) }
            case .failed(let why):
                problem = why
                offer()
            }
        }
    }

    /// Unpacks the checked zip beside it (the core clears that folder away with the download) and makes sure what
    /// came out is Firefin: an app with this one's bundle id, the version it should be, and a signature that holds.
    nonisolated private static func unpack(zip: String, version: String, bundleId: String) -> Staged {
        let fm = FileManager.default
        let folder = URL(fileURLWithPath: zip).deletingLastPathComponent().appendingPathComponent("unpacked", isDirectory: true)
        try? fm.removeItem(at: folder)
        do {
            try fm.createDirectory(at: folder, withIntermediateDirectories: true)
        } catch {
            return .failed("The update couldn't be unpacked: \(error.localizedDescription)")
        }
        func unusable(_ why: String) -> Staged {
            try? fm.removeItem(at: folder)
            return .unusable(why)
        }
        guard run("/usr/bin/ditto", ["-x", "-k", zip, folder.path]) == 0 else {
            return unusable("The downloaded update couldn't be unpacked")
        }
        let app = folder.appendingPathComponent("Firefin.app", isDirectory: true)
        guard let info = NSDictionary(contentsOf: app.appendingPathComponent("Contents/Info.plist")) as? [String: Any] else {
            return unusable("The downloaded update isn't a Firefin app")
        }
        guard info["CFBundleIdentifier"] as? String == bundleId else {
            return unusable("The downloaded update isn't Firefin")
        }
        guard info["CFBundleShortVersionString"] as? String == version else {
            return unusable("The downloaded update isn't Firefin \(version)")
        }
        guard run("/usr/bin/codesign", ["--verify", "--deep", "--strict", app.path]) == 0 else {
            return unusable("The downloaded update's signature doesn't hold")
        }
        return .ready(app.path)
    }

    nonisolated private static func run(_ tool: String, _ arguments: [String]) -> Int32 {
        let process = Process()
        process.executableURL = URL(fileURLWithPath: tool)
        process.arguments = arguments
        process.standardOutput = FileHandle.nullDevice
        process.standardError = FileHandle.nullDevice
        do {
            try process.run()
        } catch {
            return -1
        }
        process.waitUntilExit()
        return process.terminationStatus
    }

    /// Quits; a small helper (update-helper.sh, in the app's Resources) then waits for this app to be gone, moves its
    /// bundle aside, moves the new one in, removes the old one and opens the new one (or puts the old one back when
    /// the new one won't move). It's handed over as text: the file it came from is inside the bundle being replaced.
    func restart() {
        guard ready, let new = stagedApp else { return }
        guard let file = Bundle.main.url(forResource: "update-helper", withExtension: "sh"),
              let helper = try? String(contentsOf: file, encoding: .utf8) else {
            AppModel.shared.say("The update couldn't be started: its helper is missing from the app")
            return
        }
        let process = Process()
        process.executableURL = URL(fileURLWithPath: "/bin/sh")
        // Through a shell that doesn't wait for it, so the helper lives on when this app has quit.
        process.arguments = ["-c", "/bin/sh -c \"$0\" firefin-update \"$@\" > /dev/null 2>&1 &", helper,
                             String(ProcessInfo.processInfo.processIdentifier), Bundle.main.bundleURL.path, new.path]
        process.standardInput = FileHandle.nullDevice
        process.standardOutput = FileHandle.nullDevice
        process.standardError = FileHandle.nullDevice
        do {
            try process.run()
        } catch {
            AppModel.shared.say("The update couldn't be started: \(error.localizedDescription)")
            return
        }
        process.waitUntilExit()
        NSApp.terminate(nil)
    }
}

/// Profile's Updates card: the version, how it stands (with the download's bar), the button that fits (Restart to
/// update, Download, Check for updates), the switch for doing it by itself, and what's new in the version that's out.
struct UpdatesCard: View {
    @ObservedObject private var updates = UpdateModel.shared

    var body: some View {
        let s = updates.status
        let notes = s.s("notes")
        SettingsCard {
            VStack(alignment: .leading, spacing: 4) {
                Text("Firefin \(updates.current)").font(.bodyLarge).foregroundStyle(G.text)
                if !updates.line.isEmpty {
                    Text(updates.line).font(.bodySmall).foregroundStyle(updates.state == "failed" ? G.error : G.dim)
                        .fixedSize(horizontal: false, vertical: true)
                }
                if updates.downloading {
                    UpdateBar(progress: Double(s.i("percent")) / 100).padding(.top, 6)
                }
                HStack(spacing: 10) {
                    if updates.ready {
                        WhitePill(text: "Restart to update", icon: "arrow.clockwise") { updates.restart() }
                    } else if updates.showLink {
                        WhitePill(text: "Download", icon: "arrow.down") { updates.openPage() }
                    } else if updates.showDownload {
                        WhitePill(text: "Download now", icon: "arrow.down") { updates.download() }
                    }
                    GlassPill(text: "Check for updates", icon: "arrow.clockwise") { updates.check() }
                        .disabled(updates.checking || updates.downloading)
                        .opacity(updates.checking || updates.downloading ? 0.4 : 1)
                    if updates.checking { ProgressView().controlSize(.small).tint(G.accent) }
                }
                .padding(.top, 8)
            }
            .padding(.top, 6).padding(.bottom, 8)
            Divider().overlay(G.dim.opacity(0.12))
            SettingSwitch(title: "Update automatically",
                          detail: "Looks for a new version every few hours and downloads it in the background. You choose when to restart.",
                          on: updates.auto) { updates.setAuto($0) }
            if updates.available && !notes.isEmpty {
                Divider().overlay(G.dim.opacity(0.12))
                VStack(alignment: .leading, spacing: 4) {
                    Text("New in Firefin \(updates.latest)").font(.titleSmall).fontWeight(.semibold).foregroundStyle(G.text)
                    Text(notes).font(.bodySmall).foregroundStyle(G.dim).lineSpacing(3).lineLimit(14)
                        .fixedSize(horizontal: false, vertical: true)
                }
                .padding(.vertical, 10)
            }
        }
    }
}

/// How much of the download is here: a thin glass track with a bright fill.
struct UpdateBar: View {
    let progress: Double

    var body: some View {
        GeometryReader { g in
            ZStack(alignment: .leading) {
                Capsule().fill(Color.white.opacity(0.10))
                Capsule().fill(G.accent).frame(width: max(7, g.size.width * min(1, max(0, progress))))
                    .animation(.easeOut(duration: 0.2), value: progress)
            }
        }
        .frame(height: 7)
    }
}

/// A new version, offered once in glass at the top of the window: ready to restart into, or (where Firefin can't
/// replace itself) out, with a link to it. Later closes it, and so does half a minute; Profile's Updates card keeps it.
struct UpdateBanner: View {
    @ObservedObject private var updates = UpdateModel.shared

    var body: some View {
        if updates.banner && updates.available {
            HStack(spacing: 10) {
                Image(systemName: "arrow.down.circle").font(.system(size: 16, weight: .semibold)).foregroundStyle(G.text)
                Text("Firefin \(updates.latest) is \(updates.ready ? "ready" : "out")").font(.bodyMedium).fontWeight(.medium)
                    .foregroundStyle(G.text).lineLimit(1)
                WhitePill(text: updates.ready ? "Restart to update" : "Download", height: 34) {
                    withAnimation { updates.banner = false }
                    if updates.ready { updates.restart() } else { updates.openPage() }
                }
                Button { withAnimation { updates.banner = false } } label: {
                    Text("Later").font(.labelLarge).foregroundStyle(G.dim).padding(.horizontal, 10).frame(height: 34)
                        .contentShape(Capsule())
                }
                .buttonStyle(PressStyle())
            }
            .padding(.leading, 18).padding(.trailing, 10).padding(.vertical, 10)
            .floatingGlass(Capsule(), tint: 0.4)
            .padding(.top, 14)
            .transition(.move(edge: .top).combined(with: .opacity))
            .task {
                try? await Task.sleep(nanoseconds: 30_000_000_000)
                if !Task.isCancelled { await MainActor.run { withAnimation { updates.banner = false } } }
            }
        }
    }
}
