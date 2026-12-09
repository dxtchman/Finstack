import AppKit
import AVFoundation
import SwiftUI

/// The tabs along the floating bar.
enum Tab: String, CaseIterable, Identifiable {
    case media, music, profile
    var id: String { rawValue }

    var title: String {
        switch self {
        case .media: return "Media"
        case .music: return "Music"
        case .profile: return "Profile"
        }
    }

    var icon: String {
        switch self {
        case .media: return "tv.fill"
        case .music: return "music.note"
        case .profile: return "person.fill"
        }
    }
}

/// Songs from the core shown as a mix: one of For You's, a song radio, an Instant mix, a playlist from a sentence.
struct MixRef: Equatable {
    var id: String
    var title: String
    var subtitle: String = ""
    var covers: [String] = []
    var c1: String = ""
    var c2: String = ""
    /// The command that lists its songs (music.mix, music.radio, music.instantMix, music.sonicRadio, music.prompt.songs).
    var fetch: String = "music.mix"

    init(id: String, title: String, subtitle: String = "", covers: [String] = [], c1: String = "", c2: String = "", fetch: String = "music.mix") {
        self.id = id
        self.title = title
        self.subtitle = subtitle
        self.covers = covers
        self.c1 = c1
        self.c2 = c2
        self.fetch = fetch
    }

    init(mix: JSON, fetch: String = "music.mix") {
        self.init(id: mix.id, title: mix.s("title"), subtitle: mix.s("subtitle"), covers: mix["covers"] as? [String] ?? [],
                  c1: mix.s("c1"), c2: mix.s("c2"), fetch: fetch)
    }
}

/// A page opened over the tabs.
enum PageKind: Equatable {
    case album(String)
    case artist(String)
    case playlist(String, String)          // id, name
    case genre(String, String)             // family id, name
    case mix(MixRef)
    case details(String, String, String)   // account, item, season to show
    case library(String, String, String)   // account, parent, title
    case queue
    case nowPlaying
    case settings(String)                  // "media" or "music"
    case stats(String)                     // the part to show first: "" (the top) or "taste"
    case adventure
    case djDeck
}

struct PageEntry: Identifiable, Equatable {
    let id = UUID()
    let kind: PageKind
}

/// One choice in a glass menu.
struct MenuEntry: Identifiable {
    let id = UUID()
    let text: String
    var icon: String?
    var chosen = false
    let action: () -> Void

    init(_ text: String, _ icon: String? = nil, chosen: Bool = false, action: @escaping () -> Void) {
        self.text = text
        self.icon = icon
        self.chosen = chosen
        self.action = action
    }
}

/// A glass menu to show: its top right corner at [anchor] (in the window), or its top left with [fromLeft].
struct MenuRequest: Identifiable {
    let id = UUID()
    let anchor: CGPoint
    let entries: [MenuEntry]
    var fromLeft = false
}

/// A question or a picker over the window, in glass.
struct Dialog: Identifiable {
    enum Kind {
        case playlists([String])
        case confirm(title: String, text: String, button: String, action: () -> Void)
    }
    let id = UUID()
    let kind: Kind
}

/// Everything the window shows, from the core.
@MainActor
final class AppModel: ObservableObject {
    static let shared = AppModel()

    // Servers and libraries.
    @Published var accounts: [JSON] = []
    @Published var libraries: [JSON] = []
    @Published var libraryProblems: [String] = []
    @Published var started = false
    @Published var addingServer = false
    @Published var welcomeDone = UserDefaults.standard.bool(forKey: "welcomeDone") {
        didSet { UserDefaults.standard.set(welcomeDone, forKey: "welcomeDone") }
    }
    @Published var refreshing = false
    @Published var about: JSON = [:]
    @Published var glassTagline = "Liquid glass: clear, bright-edged panels that float over your content"

    // Where you are (remembered as it changes, and opened again on the next launch).
    @Published var tab: Tab = .media {
        didSet { savePlace() }
    }
    @Published var pages: [PageEntry] = [] {
        didSet { savePlace() }
    }
    @Published var mediaSection = "home" {
        didSet { savePlace() }
    }
    @Published var musicSection = "foryou" {
        didSet { savePlace() }
    }
    @Published var mediaQuery = ""
    @Published var musicQuery = ""
    @Published var songList = "all"
    @Published var barCompact = false
    /// Goes up with ⌘F: the search field on screen takes the keyboard.
    @Published var searchTick = 0
    @Published var menu: MenuRequest?
    @Published var dialog: Dialog?
    @Published var problem: String?
    /// The message showing is good news ("Updated to Firefin 0.1.9"), not something that went wrong.
    @Published var goodNews = false
    @Published var backdrop: String = UserDefaults.standard.string(forKey: "backdrop") ?? "jellyfin" {
        didSet { UserDefaults.standard.set(backdrop, forKey: "backdrop") }
    }
    /// The DJ card's colours: the theme's own (gradients.dj in the theme file).
    @Published var djColors: [Color] = [Color(hex: "#5B3FA8"), Color(hex: "#1F6A9A")]

    // Media's home.
    @Published var homeRows: [JSON] = []
    @Published var homeLoaded = false
    @Published var homeProblems: [String] = []
    @Published var homeStale = false
    /// Goes up after a film or episode closes: pages showing positions and watched marks load again.
    @Published var watchVersion = 0

    // Music.
    @Published var music: JSON = [:] {
        didSet { musicAt = Date() }
    }
    private(set) var musicAt = Date()
    @Published var queue: JSON = [:]
    @Published var musicSettings: JSON = [:]
    @Published var videoSettings: JSON = [:]
    @Published var musicStatus: JSON = [:]
    @Published var musicVersion = 0
    @Published var genreVersion = 0
    @Published var syncing = false
    @Published var syncDone = 0
    @Published var syncTotal = 0
    @Published var syncError: String?
    /// Songs whose favourite mark changed here (the lists' copies still have the old one).
    @Published var favorites: [String: Bool] = [:]

    private var problemTask: Task<Void, Never>?
    /// While the last place is being opened again (nothing is saved meanwhile).
    private var restoring = true
    private var starting = false
    private var askedSync = false
    private var lookingUpGenres = false
    private let voice: DjVoice

    init() {
        voice = DjVoice()
        Core.shared.onEvent = { [weak self] type, data in
            guard let self else { return }
            let d = data as? JSON ?? [:]
            switch type {
            case "music.state": self.music = d
            case "music.queue": self.queue = d
            case "music.sync":
                self.syncDone = d.i("done")
                self.syncTotal = d.i("total")
            case "music.error", "video.error":
                if !d.s("message").isEmpty { self.say(d.s("message")) }
            case "video.state":
                if d.b("ended") { VideoWindow.shared.close() }
            case "music.dj.say": self.voice.say(d)
            case "connect.devices": ConnectModel.shared.show(d)
            case "app.update": UpdateModel.shared.show(d)
            case "dj.deck.lights":
                let messages = (d["messages"] as? [[NSNumber]] ?? []).map { $0.map { $0.intValue } }
                DjMidi.shared.send(messages)
            // Another device sent a film or an episode here.
            case "connect.playVideo":
                self.playVideo(["id": d.s("itemId"), "accountId": d.s("accountId"), "userData": ["positionMs": d.i("startMs")]], fromStart: false)
            default: break
            }
        }
    }

    // ---------------------------------------------------------------- servers

    var musicAccount: String? {
        libraries.first { $0.s("tab") == "music" }?.s("accountId")
    }

    var mediaAccount: String? {
        libraries.first { $0.s("tab") == "movies_tv" }?.s("accountId")
    }

    func librariesFor(_ tab: String) -> [JSON] {
        libraries.filter { $0.s("tab") == tab }
    }

    func serverName(_ accountId: String) -> String {
        accounts.first { $0.id == accountId }?.o("server").s("name") ?? "A server"
    }

    /// A DJ voice sample (from the DJ voice settings), said as the DJ's lines are.
    func djSample(_ r: JSON) {
        voice.say(r)
    }

    /// Everything from the core, then the servers are asked quietly for what changed.
    func start() async {
        guard !starting, !started else { return }
        starting = true
        if let problem = Core.shared.startProblem { say(problem) }
        await loadAccounts()
        about = (try? await Core.shared.obj("core.info")) ?? [:]
        if let t = try? await Core.shared.obj("themes.get", ["id": "glass"]) {
            if !t.s("tagline").isEmpty { glassTagline = t.s("tagline") }
            let dj = (t.o("gradients").o("dj")["colors"] as? [String] ?? []).map { Color(hex: $0) }
            if dj.count >= 2 { djColors = dj }
        }
        musicSettings = (try? await Core.shared.obj("music.settings.get")) ?? [:]
        videoSettings = (try? await Core.shared.obj("video.settings.get")) ?? [:]
        await loadLibraries(refresh: false)
        if let s = try? await Core.shared.obj("music.state") { music = s }
        if let q = try? await Core.shared.obj("music.queue") { queue = q }
        ConnectModel.shared.start()
        UpdateModel.shared.start()
        await loadSavedHome()
        await loadMusicStatus()
        restorePlace()
        started = true
        if !accounts.isEmpty { await refresh() }
    }

    /// Asks the servers for the libraries and Media's home at the same time; the music copy catches up after.
    func refresh() async {
        guard !refreshing else { return }
        refreshing = true
        async let libs: Void = loadLibraries(refresh: true)
        async let home: Void = loadHome()
        _ = await (libs, home)
        refreshing = false
        await loadMusicStatus()
        if musicAccount != nil, !musicNeverSynced { Task { await syncMusic() } }
    }

    func loadAccounts() async {
        accounts = (try? await Core.shared.call("accounts.list")) as? [JSON] ?? []
    }

    func loadLibraries(refresh: Bool) async {
        do {
            let r = try await Core.shared.obj("libraries.list", ["refresh": refresh, "imageWidth": 640])
            libraries = r.a("libraries")
            libraryProblems = r.a("errors").map { "\(serverName($0.s("accountId"))): \($0.s("message"))" }
        } catch {
            libraryProblems = [error.localizedDescription]
        }
    }

    /// Last time's rows from this Mac, so Media isn't empty while the servers are asked.
    private func loadSavedHome() async {
        guard homeRows.isEmpty, let r = try? await Core.shared.obj("home.rows", ["tab": "movies_tv", "cached": true]) else { return }
        if !r.a("rows").isEmpty, homeRows.isEmpty {
            homeRows = r.a("rows")
            homeLoaded = true
        }
    }

    func loadHome() async {
        guard !accounts.isEmpty else { return }
        do {
            let r = try await Core.shared.obj("home.rows", ["tab": "movies_tv"])
            homeRows = r.a("rows")
            homeStale = r.b("stale")
            homeProblems = r.a("errors").map { "\(serverName($0.s("accountId"))): \($0.s("message"))" }
        } catch {
            homeProblems = [error.localizedDescription]
        }
        homeLoaded = true
    }

    func signedIn() async {
        await loadAccounts()
        await loadLibraries(refresh: false)
        addingServer = false
        pages.removeAll()
        homeRows = []
        homeLoaded = false
        await loadHome()
        await loadMusicStatus()
    }

    func signOut(_ accountId: String) async {
        _ = try? await Core.shared.call("accounts.remove", ["accountId": accountId])
        await loadAccounts()
        await loadLibraries(refresh: false)
        pages.removeAll()
        homeRows = []
        homeLoaded = false
        await loadHome()
    }

    // ---------------------------------------------------------------- music library

    var musicNeverSynced: Bool { musicStatus.a("libraries").isEmpty }

    func loadMusicStatus() async {
        guard let account = musicAccount else { return }
        musicStatus = (try? await Core.shared.obj("music.status", ["accountId": account])) ?? [:]
    }

    /// The first time Music opens, the library is copied to this Mac; after that, Refresh does it.
    func musicOpened() async {
        guard !askedSync, musicAccount != nil else { return }
        askedSync = true
        await loadMusicStatus()
        if musicNeverSynced { await syncMusic() }
    }

    /// Brings the music library copy up to date (only what changed, unless [full]).
    func syncMusic(full: Bool = false) async {
        guard let account = musicAccount, !syncing else { return }
        syncing = true
        syncDone = 0
        syncTotal = 0
        syncError = nil
        do {
            musicStatus = try await Core.shared.obj("music.sync", ["accountId": account, "full": full])
            musicVersion += 1
            lookUpArtistGenres(account)
            Task { _ = try? await Core.shared.obj("music.sound.sync", ["accountId": account]) }
        } catch {
            syncError = error.localizedDescription
        }
        syncing = false
    }

    /// What the well-known artists really play, from MusicBrainz, a batch at a time in the background.
    private func lookUpArtistGenres(_ account: String) {
        guard !lookingUpGenres else { return }
        lookingUpGenres = true
        Task {
            var batches = 0
            while true {
                guard let r = try? await Core.shared.obj("music.artistGenres.fetch", ["accountId": account, "limit": 40]) else { break }
                if r.i("fetched") > 0 { batches += 1 }
                if r.i("left") == 0 || r.i("fetched") == 0 { break }
                if batches % 5 == 0 { genreVersion += 1 }
            }
            if batches > 0 { genreVersion += 1 }
            lookingUpGenres = false
        }
    }

    // ---------------------------------------------------------------- where you are

    /// Keeps the tab, its sections and the page on top (when it can be opened again from its ids) in the core's
    /// settings, so the next launch opens where you left off.
    private func savePlace() {
        guard !restoring else { return }
        var place: JSON = ["tab": tab.rawValue, "musicSection": musicSection, "mediaSection": mediaSection]
        for entry in pages.reversed() {
            if let page = Self.placeOf(entry.kind) {
                place["page"] = page
                break
            }
        }
        _ = Core.shared.callNow("settings.set", ["key": "ui.place", "value": place])
    }

    /// A page as its saved ids; nil for pages that can't be opened again from them (a mix, the queue, Now playing).
    private static func placeOf(_ kind: PageKind) -> JSON? {
        switch kind {
        case .album(let id): return ["kind": "album", "id": id]
        case .artist(let id): return ["kind": "artist", "id": id]
        case .playlist(let id, let name): return ["kind": "playlist", "id": id, "name": name]
        case .genre(let id, let name): return ["kind": "genre", "id": id, "name": name]
        case .details(let account, let id, let season): return ["kind": "details", "accountId": account, "id": id, "season": season]
        case .library(let account, let id, let name): return ["kind": "library", "accountId": account, "id": id, "name": name]
        case .settings(let which): return ["kind": "settings", "id": which]
        case .stats: return ["kind": "stats"]
        default: return nil
        }
    }

    /// The page saved by [savePlace], to open again; nil when it can't be (or its server or music library is gone).
    private func kindOf(_ page: JSON) -> PageKind? {
        let id = page.s("id")
        let account = page.s("accountId")
        let music = musicAccount != nil
        let kind = page.s("kind")
        if kind == "settings" {
            return id == "media" || id == "music" ? PageKind.settings(id) : nil
        }
        if kind == "details" || kind == "library" {
            guard !id.isEmpty, accounts.contains(where: { $0.id == account }) else { return nil }
            if kind == "details" { return PageKind.details(account, id, page.s("season")) }
            return PageKind.library(account, id, page.s("name"))
        }
        // The rest are music's.
        guard music else { return nil }
        if kind == "stats" { return PageKind.stats("") }
        guard !id.isEmpty else { return nil }
        switch kind {
        case "album": return PageKind.album(id)
        case "artist": return PageKind.artist(id)
        case "playlist": return PageKind.playlist(id, page.s("name"))
        case "genre": return PageKind.genre(id, page.s("name"))
        default: return nil
        }
    }

    /// Opens the tab, sections and page you were on when the app last closed.
    private func restorePlace() {
        defer { restoring = false }
        guard !accounts.isEmpty,
              let place = Core.shared.callNow("settings.get", ["key": "ui.place", "default": JSON()]) as? JSON,
              !place.isEmpty else { return }
        if let t = Tab(rawValue: place.s("tab")) { tab = t }
        if musicSections.contains(where: { $0.id == place.s("musicSection") }) { musicSection = place.s("musicSection") }
        if !place.s("mediaSection").isEmpty { mediaSection = place.s("mediaSection") }
        if let kind = kindOf(place.o("page")) { pages = [PageEntry(kind: kind)] }
    }

    func open(_ kind: PageKind) {
        menu = nil
        // Already showing (a second click, Now playing from the menu while it's open).
        if pages.last?.kind == kind { return }
        withAnimation(.spring(response: 0.38, dampingFraction: 0.86)) { pages.append(PageEntry(kind: kind)) }
    }

    func back() {
        guard !pages.isEmpty else { return }
        menu = nil
        withAnimation(.spring(response: 0.38, dampingFraction: 0.86)) { _ = pages.removeLast() }
    }

    func choose(_ tab: Tab) {
        menu = nil
        withAnimation(.easeOut(duration: 0.2)) {
            pages.removeAll()
            self.tab = tab
            barCompact = false
        }
    }

    /// The tab's own settings (⌘,): Media's or Music's; Profile is settings itself.
    func openSettings() {
        switch tab {
        case .media: open(.settings("media"))
        case .music: open(.settings("music"))
        case .profile: break
        }
    }

    /// Where clicking a film, show, season, episode, collection or person goes.
    func openItem(_ item: JSON) {
        if item.s("type") == "season", !item.s("seriesId").isEmpty {
            open(.details(item.s("accountId"), item.s("seriesId"), item.id))
        } else {
            open(.details(item.s("accountId"), item.id, ""))
        }
    }

    /// Good news, shown where problems are (with a tick rather than a warning).
    func tell(_ text: String) {
        say(text)
        goodNews = true
    }

    func say(_ text: String) {
        goodNews = false
        withAnimation(.spring(response: 0.35, dampingFraction: 0.8)) { problem = text }
        problemTask?.cancel()
        problemTask = Task { [weak self] in
            try? await Task.sleep(nanoseconds: 5_000_000_000)
            if !Task.isCancelled { withAnimation(.easeOut(duration: 0.25)) { self?.problem = nil } }
        }
    }

    // ---------------------------------------------------------------- playing music

    var song: JSON? {
        let s = music.o("song")
        return s.isEmpty ? nil : s
    }

    var playing: Bool { music.b("playing") }

    /// Where the song is now: the core's position moved on by the time since it said.
    func position() -> Double {
        let at = music.d("positionMs")
        guard playing else { return at }
        let speed = music["speed"] == nil ? 1 : music.d("speed")
        let now = at + Date().timeIntervalSince(musicAt) * 1000 * speed
        let duration = music.d("durationMs")
        return duration > 0 ? min(duration, now) : now
    }

    /// Runs a player command and keeps the state (and the queue) it answers with.
    func command(_ method: String, _ params: JSON = [:], thenQueue: Bool = false) {
        Task {
            do {
                let r = try await Core.shared.call(method, params)
                if let s = r as? JSON {
                    if s["playing"] != nil { music = s }
                    if s["entries"] != nil { queue = s }
                }
                if thenQueue, let q = try? await Core.shared.obj("music.queue") { queue = q }
            } catch {
                say(error.localizedDescription)
            }
        }
    }

    /// Plays songs: `albumId`, `artistId` or `ids` in [what].
    func playMusic(_ what: JSON, startId: String? = nil, shuffle: Bool = false) {
        guard let account = musicAccount else { return }
        var p = what
        p["accountId"] = account
        p["shuffle"] = shuffle
        if let startId, !startId.isEmpty { p["startId"] = startId }
        command("music.play", p, thenQueue: true)
    }

    /// Plays a list of songs from [start] (a window of a long list around it: the queue doesn't need all of it).
    func playSongs(_ songs: [JSON], start: JSON? = nil, shuffle: Bool = false) {
        var list = songs
        if list.count > 500 {
            let at = start.flatMap { s in list.firstIndex { $0.id == s.id } } ?? 0
            list = Array(list[max(0, at - 50)..<min(list.count, max(0, at - 50) + 500)])
        }
        playMusic(["ids": list.map { $0.id }], startId: start?.id, shuffle: shuffle)
    }

    func addToQueue(_ what: JSON, next: Bool) {
        guard let account = musicAccount else { return }
        var p = what
        p["accountId"] = account
        p["next"] = next
        command("music.queue.add", p)
    }

    func cycleRepeat() {
        let next: String
        switch music.s("repeat") {
        case "all": next = "one"
        case "one": next = "off"
        default: next = "all"
        }
        command("music.setRepeat", ["mode": next])
    }

    /// The whole library shuffled (up to 1000 songs picked at random).
    func shuffleLibrary() {
        guard let account = musicAccount else { return }
        Task {
            do {
                let r = try await Core.shared.obj("music.songs", ["accountId": account, "sortBy": "random", "limit": 1000])
                if !r.a("items").isEmpty { playMusic(["ids": r.a("items").map { $0.id }]) }
            } catch { say(error.localizedDescription) }
        }
    }

    func setMusicSetting(_ key: String, _ value: Any) {
        musicSettings[key] = value
        Task {
            do { musicSettings = try await Core.shared.obj("music.settings.set", [key: value]) } catch { say(error.localizedDescription) }
        }
    }

    func setSound(_ key: String, _ value: Any) {
        var sound = musicSettings.o("sound")
        sound[key] = value
        setMusicSetting("sound", sound)
    }

    func setEq(_ key: String, _ value: Any) {
        var eq = musicSettings.o("sound").o("eq")
        eq[key] = value
        setSound("eq", eq)
    }

    func setVideoSetting(_ key: String, _ value: Any) {
        videoSettings[key] = value
        Task {
            do { videoSettings = try await Core.shared.obj("video.settings.set", [key: value]) } catch { say(error.localizedDescription) }
        }
    }

    func isFavorite(_ song: JSON) -> Bool {
        favorites[song.id] ?? song.o("userData").b("favorite")
    }

    func setFavorite(_ song: JSON) {
        guard let account = musicAccount else { return }
        let want = !isFavorite(song)
        favorites[song.id] = want
        Task {
            do {
                _ = try await Core.shared.obj("music.setFavorite", ["accountId": account, "id": song.id, "favorite": want])
            } catch {
                favorites[song.id] = !want
                say(error.localizedDescription)
            }
        }
    }

    /// Leaves a song or its artist out of every mix and song radio (undone on the taste page).
    func block(_ song: JSON, artist: Bool) {
        guard let account = musicAccount else { return }
        let name = artist ? (song.artistLine.components(separatedBy: ", ").first ?? "") : song.s("name")
        Task {
            do {
                _ = try await Core.shared.obj("music.block", ["accountId": account, "kind": artist ? "artist" : "song",
                                                               "id": artist ? name : song.id, "name": name])
                musicVersion += 1
            } catch { say(error.localizedDescription) }
        }
    }

    func openRadio(_ song: JSON, instant: Bool) {
        let name = song.s("name")
        open(.mix(MixRef(id: song.id, title: instant ? "Instant mix" : "\(name) radio",
                         subtitle: instant ? "From your server, like \(name)" : "Songs like \(name)",
                         covers: [song.o("images").s("primary")], fetch: instant ? "music.instantMix" : "music.radio")))
    }

    func openSonicRadio(_ song: JSON) {
        let name = song.s("name")
        open(.mix(MixRef(id: song.id, title: "\(name) sonic radio", subtitle: "Songs that sound like \(name)",
                         covers: [song.o("images").s("primary")], fetch: "music.sonicRadio")))
    }

    /// "Send to DJ Deck": onto the DJ Deck's list (and straight onto a deck that has nothing on it), then the deck.
    func sendToDeck(_ ids: [String]) {
        guard let account = musicAccount else { return }
        Task {
            do {
                let r = try await Core.shared.obj("dj.deck.send", ["accountId": account, "ids": ids])
                if !r.s("message").isEmpty { tell(r.s("message")) }
                open(.djDeck)
            } catch {
                say(error.localizedDescription)
            }
        }
    }

    /// A song's menu: queue it, go to its album or artist, like it, add it to a playlist, radio, leave it out.
    func songMenu(_ song: JSON, showAlbum: Bool, onRemove: (() -> Void)? = nil) -> [MenuEntry] {
        var e: [MenuEntry] = []
        e.append(MenuEntry("Play next", "text.line.first.and.arrowtriangle.forward") { self.addToQueue(["ids": [song.id]], next: true) })
        e.append(MenuEntry("Add to queue", "text.append") { self.addToQueue(["ids": [song.id]], next: false) })
        if showAlbum, !song.s("albumId").isEmpty {
            e.append(MenuEntry("Go to album", "square.stack") { self.open(.album(song.s("albumId"))) })
        }
        let artistId = song.a("albumArtists").first?.id ?? ""
        if !artistId.isEmpty {
            e.append(MenuEntry("Go to artist", "person") { self.open(.artist(artistId)) })
        }
        let fav = isFavorite(song)
        e.append(MenuEntry(fav ? "Remove from favorites" : "Add to favorites", fav ? "heart.fill" : "heart") { self.setFavorite(song) })
        e.append(MenuEntry("Add to playlist…", "text.badge.plus") { self.dialog = Dialog(kind: .playlists([song.id])) })
        e.append(MenuEntry("Send to DJ Deck", "dial.medium") { self.sendToDeck([song.id]) })
        e.append(MenuEntry("Song radio", "dot.radiowaves.left.and.right") { self.openRadio(song, instant: false) })
        e.append(MenuEntry("Sonic radio", "waveform") { self.openSonicRadio(song) })
        e.append(MenuEntry("Instant mix", "sparkles") { self.openRadio(song, instant: true) })
        e.append(MenuEntry("Don't play this song", "nosign") { self.block(song, artist: false) })
        e.append(MenuEntry("Don't play this artist", "person.crop.circle.badge.xmark") { self.block(song, artist: true) })
        if let onRemove {
            e.append(MenuEntry("Remove from this playlist", "minus.circle") { onRemove() })
        }
        return e
    }

    // ---------------------------------------------------------------- films and shows

    /// Plays a film or episode in its own window; a show starts at its next episode.
    func watch(_ item: JSON, fromStart: Bool = false) {
        switch item.s("type") {
        case "movie", "episode", "video", "music_video", "musicVideo":
            playVideo(item, fromStart: fromStart)
        case "series":
            Task {
                let r = try? await Core.shared.obj("tv.nextUp", ["accountId": item.s("accountId"), "seriesId": item.id])
                if let next = r?.o("item"), !next.isEmpty { playVideo(next, fromStart: false) } else { openItem(item) }
            }
        default:
            openItem(item)
        }
    }

    func playVideo(_ item: JSON, fromStart: Bool) {
        let start = fromStart ? 0 : item.o("userData").i("positionMs")
        let account = item.s("accountId").isEmpty ? (mediaAccount ?? "") : item.s("accountId")
        VideoWindow.shared.show()
        Task {
            do {
                _ = try await Core.shared.call("video.open", ["accountId": account, "itemId": item.id, "startMs": start])
                if let s = try? await Core.shared.obj("music.state") { music = s }
            } catch {
                say(error.localizedDescription)
                VideoWindow.shared.close()
            }
        }
    }

    /// After a film or episode closes: positions and watched marks have changed.
    func afterVideo() {
        watchVersion += 1
        Task { await loadHome() }
    }

    // ---------------------------------------------------------------- the keyboard

    /// Escape goes back, Space plays and pauses (not while typing), ⌘F searches. True when it was used.
    func key(_ event: NSEvent) -> Bool {
        // The DJ Deck plays from the keyboard: its keys (down and up) go to it first while it shows.
        let deckShows = pages.last?.kind == .djDeck && dialog == nil && menu == nil && !VideoWindow.shared.owns(event.window)
        if event.type == .keyUp { return deckShows && DeckModel.shared.key(event) }
        if deckShows && DeckModel.shared.key(event) { return true }
        let mods = event.modifierFlags.intersection(.deviceIndependentFlagsMask).subtracting([.capsLock, .numericPad, .function])
        let typing = event.window?.firstResponder is NSTextView
        if VideoWindow.shared.owns(event.window) {
            guard mods.isEmpty, !typing else { return false }
            switch event.keyCode {
            case 49: command("video.toggle")
            case 123: command("video.seek", ["offsetMs": -10_000])
            case 124: command("video.seek", ["offsetMs": 10_000])
            default: return false
            }
            return true
        }
        switch event.keyCode {
        case 53:  // Escape
            if dialog != nil { dialog = nil; return true }
            if menu != nil { menu = nil; return true }
            if typing {
                _ = event.window?.makeFirstResponder(nil)
                return true
            }
            if !pages.isEmpty { back(); return true }
            if addingServer && !accounts.isEmpty { addingServer = false; return true }
            return false
        case 49:  // Space
            guard mods.isEmpty, !typing, song != nil else { return false }
            command("music.toggle")
            return true
        default:
            if mods == .command, event.charactersIgnoringModifiers?.lowercased() == "f" {
                menu = nil
                if !pages.isEmpty {
                    withAnimation(.easeOut(duration: 0.2)) { pages.removeAll() }
                }
                if tab == .profile { tab = .media }
                searchTick += 1
                return true
            }
            return false
        }
    }
}

/// The DJ's lines: the PC voice's file when it made the line in time, else this Mac's own voice; the music is
/// turned down while it talks.
@MainActor
final class DjVoice: NSObject, AVSpeechSynthesizerDelegate, AVAudioPlayerDelegate {
    private let speech = AVSpeechSynthesizer()
    private var player: AVAudioPlayer?

    override init() {
        super.init()
        speech.delegate = self
    }

    func say(_ line: JSON) {
        let wav = line.s("wav")
        if !wav.isEmpty, let p = try? AVAudioPlayer(contentsOf: URL(fileURLWithPath: wav)) {
            duck(true)
            player = p
            p.delegate = self
            p.play()
            return
        }
        let text = line.s("text")
        guard !text.isEmpty else { return }
        duck(true)
        speech.speak(AVSpeechUtterance(string: text))
    }

    /// A sample line ("Hey, I'm …"), from the DJ voice settings.
    func sample(_ r: JSON) {
        say(r)
    }

    private func duck(_ on: Bool) {
        Task { _ = try? await Core.shared.obj("music.duck", ["on": on]) }
    }

    nonisolated func speechSynthesizer(_ synthesizer: AVSpeechSynthesizer, didFinish utterance: AVSpeechUtterance) {
        Task { @MainActor in self.duck(false) }
    }

    nonisolated func audioPlayerDidFinishPlaying(_ player: AVAudioPlayer, successfully flag: Bool) {
        Task { @MainActor in self.duck(false) }
    }
}
