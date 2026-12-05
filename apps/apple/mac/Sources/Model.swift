import AppKit
import SwiftUI

/// What the sidebar picks.
enum Page: String, CaseIterable, Identifiable {
    case media, forYou, search, songs, albums, artists, playlists, genres, local, radio, settings
    var id: String { rawValue }

    var title: String {
        switch self {
        case .media: return "Media"
        case .forYou: return "For You"
        case .search: return "Search"
        case .songs: return "Songs"
        case .albums: return "Albums"
        case .artists: return "Artists"
        case .playlists: return "Playlists"
        case .genres: return "Genres"
        case .local: return "On This Mac"
        case .radio: return "Radio"
        case .settings: return "Settings"
        }
    }

    var symbol: String {
        switch self {
        case .media: return "tv"
        case .forYou: return "sparkles"
        case .search: return "magnifyingglass"
        case .songs: return "music.note"
        case .albums: return "square.stack"
        case .artists: return "music.mic"
        case .playlists: return "music.note.list"
        case .genres: return "square.grid.2x2"
        case .local: return "internaldrive"
        case .radio: return "dot.radiowaves.left.and.right"
        case .settings: return "gearshape"
        }
    }

    static let library: [Page] = [.songs, .albums, .artists, .playlists, .genres, .local, .radio]
}

/// An album, artist, playlist, genre or mix opened over the page.
struct Detail: Equatable {
    var kind: String          // album, artist, playlist, genre, mix, prompt, songs
    var id: String = ""
    var title: String = ""
    var subtitle: String = ""
    var family: String = ""
    var colors: [String] = []
    var songs: [JSON] = []

    static func == (a: Detail, b: Detail) -> Bool { a.kind == b.kind && a.id == b.id && a.title == b.title }
}

/// Everything the window shows, from the core.
@MainActor
final class AppModel: ObservableObject {
    static let shared = AppModel()

    @Published var accounts: [JSON] = []
    @Published var libraries: [JSON] = []
    @Published var music: JSON = [:]
    @Published var page: Page = .media
    @Published var detail: Detail?
    @Published var problem: String?
    @Published var started = false
    @Published var showPlayer = false
    @Published var backdrop: String = UserDefaults.standard.string(forKey: "backdrop") ?? "jellyfin" {
        didSet { UserDefaults.standard.set(backdrop, forKey: "backdrop") }
    }

    private var problemTask: Task<Void, Never>?

    init() {
        Core.shared.onEvent = { [weak self] type, data in
            guard let self else { return }
            switch type {
            case "music.state": if let s = data as? JSON { self.music = s }
            case "music.error", "video.error": if let m = (data as? JSON)?.s("message"), !m.isEmpty { self.say(m) }
            case "video.state": if (data as? JSON)?.b("ended") == true { VideoWindow.shared.close() }
            default: break
            }
        }
    }

    var musicAccount: String {
        libraries.first { $0.s("tab") == "music" }?.s("accountId") ?? accounts.first?.s("id") ?? ""
    }
    var mediaAccount: String {
        libraries.first { $0.s("tab") == "movies_tv" }?.s("accountId") ?? accounts.first?.s("id") ?? ""
    }
    var song: JSON? { let s = music.o("song"); return s.isEmpty ? nil : s }

    func refresh() async {
        if let problem = Core.shared.startProblem { say(problem) }
        accounts = (try? await Core.shared.call("accounts.list")) as? [JSON] ?? []
        started = true
        guard !accounts.isEmpty else { return }
        libraries = (try? await Core.shared.obj("libraries.list"))?.a("libraries") ?? []
        if let s = try? await Core.shared.obj("music.state") { music = s }
    }

    func say(_ text: String) {
        problem = text
        problemTask?.cancel()
        problemTask = Task { [weak self] in
            try? await Task.sleep(nanoseconds: 5_000_000_000)
            if !Task.isCancelled { self?.problem = nil }
        }
    }

    func open(_ page: Page) {
        detail = nil
        self.page = page
    }

    /// Runs a player command and keeps its state.
    func player(_ method: String, _ params: JSON = [:]) {
        Task {
            do {
                let r = try await Core.shared.call(method, params)
                if let s = r as? JSON, s["playing"] != nil { music = s }
            } catch {
                say(error.localizedDescription)
            }
        }
    }

    func play(ids: [String], start: String? = nil, shuffle: Bool = false) {
        var p: JSON = ["accountId": musicAccount, "ids": ids, "shuffle": shuffle]
        if let start { p["startId"] = start }
        player("music.play", p)
    }

    func playVideo(_ item: JSON) {
        let start = item.o("userData").i("positionMs")
        VideoWindow.shared.show()
        Task {
            do {
                _ = try await Core.shared.call("video.open", ["accountId": item.s("accountId").isEmpty ? mediaAccount : item.s("accountId"),
                                                              "itemId": item.id, "startMs": start])
            } catch {
                say(error.localizedDescription)
                VideoWindow.shared.close()
            }
        }
    }

    /// Plays a film or episode; a show starts at its next episode.
    func watch(_ item: JSON) {
        switch item.s("type") {
        case "movie", "episode", "video", "musicVideo": playVideo(item)
        case "series":
            Task {
                let r = try? await Core.shared.obj("tv.nextUp", ["accountId": item.s("accountId"), "seriesId": item.id])
                if let next = r?.a("items").first { playVideo(next) } else { say("Nothing up next in \(item.s("name"))") }
            }
        default: break
        }
    }
}
