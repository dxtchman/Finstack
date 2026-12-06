import AppKit
import SwiftUI
import UniformTypeIdentifiers

let musicSections: [ChipItem] = [
    ChipItem(id: "foryou", title: "For You"), ChipItem(id: "songs", title: "Songs"), ChipItem(id: "albums", title: "Albums"),
    ChipItem(id: "artists", title: "Artists"), ChipItem(id: "playlists", title: "Playlists"), ChipItem(id: "genres", title: "Genres"),
    ChipItem(id: "local", title: "Local"), ChipItem(id: "radio", title: "Radio"),
]

let smartLists: [ChipItem] = [
    ChipItem(id: "all", title: "All"), ChipItem(id: "favorites", title: "Favorites"), ChipItem(id: "recentlyAdded", title: "Recently added"),
    ChipItem(id: "recentlyPlayed", title: "Recently played"), ChipItem(id: "mostPlayed", title: "Most played"),
]

/// The Music tab: the search field, the sections (For You, Songs, Albums, Artists, Playlists, Genres, Local, Radio),
/// how the library copy is going, and the section's page.
struct MusicTab: View {
    @EnvironmentObject var model: AppModel

    var body: some View {
        if model.musicAccount == nil {
            VStack(spacing: 0) {
                Note("There's no music library on your servers.")
                Spacer()
            }
        } else {
            VStack(spacing: 0) {
                GlassSearchField(text: $model.musicQuery, placeholder: "Search your music")
                ChipRow(chips: musicSections, selected: model.musicSection) { id in
                    withAnimation(.easeOut(duration: 0.18)) { model.musicSection = id }
                }
                if model.syncing {
                    HStack(spacing: 12) {
                        ProgressView().controlSize(.small).tint(G.accent)
                        Text(model.syncTotal > 0 ? "Copying your music library: \(grouped(model.syncDone)) of \(grouped(model.syncTotal))"
                             : "Copying your music library")
                            .font(.bodyMedium).foregroundStyle(G.text)
                        Spacer()
                    }
                    .padding(12)
                    .glassCard(RoundedRectangle(cornerRadius: 14, style: .continuous))
                    .padding(.horizontal, 16).padding(.vertical, 4)
                    .transition(.opacity)
                } else if let e = model.syncError {
                    ProblemCard(title: "Your music library couldn't be copied to this Mac", lines: [e],
                                action: ("Try again", { _ = Task { await model.syncMusic() } }))
                }
                SectionStack(ids: musicSections.map { $0.id }, current: model.musicSection) { id in
                    MusicSectionView(section: id)
                }
            }
            .animation(.easeOut(duration: 0.2), value: model.syncing)
            .task { await model.musicOpened() }
        }
    }
}

struct MusicSectionView: View {
    let section: String

    var body: some View {
        switch section {
        case "foryou": ForYouSection()
        case "songs": SongsSection()
        case "albums": AlbumsSection()
        case "artists": ArtistsSection()
        case "playlists": PlaylistsSection()
        case "genres": GenresSection()
        case "local": LocalSection()
        default: RadioSection()
        }
    }
}

// ---------------------------------------------------------------- the lists, from the core's copy of the library

/// One of the Music tab's lists (songs, albums, artists, playlists) from the core's copy, a page at a time.
@MainActor
final class MusicListModel: ObservableObject {
    let method: String
    @Published var items: [JSON] = []
    @Published var total = -1
    @Published var loading = false
    @Published var error: String?
    /// Playlists: the ones the DJ made, which head the list (music.playlists' dj, with the first page).
    @Published var dj: [JSON] = []
    private var account = ""
    private var query = ""
    private var sortBy = ""
    private var extra: JSON = [:]
    private var key = ""
    private var generation = 0

    init(_ method: String) {
        self.method = method
    }

    var canLoadMore: Bool { !loading && error == nil && (total < 0 || items.count < total) }

    /// The first page for this account, search, copy of the library and [tag] (nothing happens when that's what's
    /// already shown).
    func show(account: String, query: String, version: Int, tag: String = "", sortBy: String = "", extra: JSON = [:]) async {
        let k = "\(account)|\(query)|\(version)|\(tag)|\(sortBy)"
        guard k != key else { return }
        key = k
        generation += 1
        self.account = account
        self.query = query
        self.sortBy = sortBy
        self.extra = extra
        items = []
        total = -1
        error = nil
        loading = false
        await load()
    }

    /// The next page.
    func load(limit: Int = 200) async {
        guard canLoadMore, !account.isEmpty else { return }
        let asked = generation
        loading = true
        var p: JSON = ["accountId": account, "start": items.count, "limit": limit]
        if !sortBy.isEmpty { p["sortBy"] = sortBy }
        if !query.isEmpty { p["search"] = query }
        for (k, v) in extra { p[k] = v }
        do {
            let first = items.isEmpty
            let page = try await Core.shared.obj(method, p)
            guard asked == generation else { return }
            if first { dj = page.a("dj") }
            items += page.a("items")
            total = page["total"] == nil ? items.count : page.i("total")
        } catch {
            if asked == generation { self.error = error.localizedDescription }
        }
        if asked == generation { loading = false }
    }

    /// Loads on (bigger pages) until row [index] is in the list: the letter scrubber jumps there.
    func loadThrough(_ index: Int) async {
        var n = 0
        while items.count <= index && canLoadMore && n < 40 {
            n += 1
            await load(limit: 1000)
        }
    }
}

/// Where each letter starts in a list (music.letters).
func musicLetters(_ account: String?, _ kind: String, family: String? = nil) async -> [(String, Int)] {
    guard let account else { return [] }
    var p: JSON = ["accountId": account, "kind": kind]
    if let family { p["family"] = family }
    let r = try? await Core.shared.obj("music.letters", p)
    return readLetters(r?["letters"])
}

/// "1,234 albums".
struct CountLine: View {
    let total: Int
    let one: String
    let many: String

    var body: some View {
        if total > 0 {
            Text("\(grouped(total)) \(total == 1 ? one : many)").font(.labelMedium).foregroundStyle(G.dim)
                .frame(maxWidth: .infinity, alignment: .leading)
                .padding(.horizontal, 20).padding(.bottom, 6)
        }
    }
}

/// A list's error, or why it's empty.
struct ListStatus: View {
    @EnvironmentObject var model: AppModel
    @ObservedObject var list: MusicListModel
    let query: String
    let empty: String

    var body: some View {
        if let e = list.error {
            Note(e, error: true)
        } else if list.items.isEmpty && list.dj.isEmpty && !list.loading && list.total == 0 && !model.syncing && model.syncError == nil {
            Note(query.isEmpty ? empty : "Nothing matches “\(query)”.")
        }
    }
}

/// A grid from a paged list, loading more near its end, with the letter scrubber down the right.
struct MusicGrid<Cell: View>: View {
    @EnvironmentObject var model: AppModel
    @Environment(\.pageWidth) private var pageWidth
    @ObservedObject var list: MusicListModel
    let letters: [(String, Int)]
    var minWidth: CGFloat = 170
    var spacing: CGFloat = 14
    @ViewBuilder let cell: (Int, JSON) -> Cell

    var body: some View {
        let columns = [GridItem(.adaptive(minimum: minWidth * artScale(pageWidth)), spacing: spacing, alignment: .top)]
        ScrollViewReader { proxy in
            PageScroll {
                VStack(spacing: 0) {
                    LazyVGrid(columns: columns, alignment: .leading, spacing: 16) {
                        ForEach(Array(list.items.enumerated()), id: \.offset) { i, item in
                            cell(i, item)
                                .id(i)
                                .onAppear {
                                    if i >= list.items.count - 40 && list.canLoadMore { Task { await list.load() } }
                                }
                        }
                    }
                    if list.loading { Spinner() }
                    BottomRoom()
                }
                .padding(.leading, 16).padding(.trailing, letters.count > 1 ? 34 : 16).padding(.top, 4)
            }
            .overlay(alignment: .trailing) {
                if letters.count > 1 {
                    LetterScrubber(letters: letters) { start in
                        Task {
                            await list.loadThrough(start)
                            proxy.scrollTo(min(start, max(0, list.items.count - 1)), anchor: .top)
                        }
                    }
                    .padding(.top, 4).padding(.bottom, G.bottomRoom + (model.song != nil ? G.miniRoom : 0))
                }
            }
        }
    }
}

// ---------------------------------------------------------------- Songs, Albums, Artists

struct SongsSection: View {
    @EnvironmentObject var model: AppModel
    @StateObject private var list = MusicListModel("music.songs")
    @State private var letters: [(String, Int)] = []

    var body: some View {
        let query = model.musicQuery.trimmingCharacters(in: .whitespaces)
        VStack(spacing: 0) {
            ScrollView(.horizontal, showsIndicators: false) {
                HStack(spacing: 8) {
                    ForEach(smartLists) { c in
                        Chip(text: c.title, selected: model.songList == c.id, small: true) { model.songList = c.id }
                    }
                    if query.isEmpty {
                        Chip(text: "Shuffle all", small: true) { model.shuffleLibrary() }
                    }
                }
                .padding(.horizontal, 16).padding(.bottom, 8)
            }
            CountLine(total: list.total, one: "song", many: "songs")
            ListStatus(list: list, query: query, empty: emptyText)
            MusicGrid(list: list, letters: model.songList == "all" && query.isEmpty ? letters : []) { _, song in
                SongCard(song: song) { model.playSongs(list.items, start: song) }
            }
        }
        .task(id: "\(model.musicAccount ?? "")|\(model.songList)|\(query)|\(model.musicVersion)") {
            if !query.isEmpty { try? await Task.sleep(nanoseconds: 300_000_000) }
            guard !Task.isCancelled, let account = model.musicAccount else { return }
            let all = model.songList == "all"
            await list.show(account: account, query: query, version: model.musicVersion, tag: model.songList,
                            sortBy: all ? "name" : "", extra: all ? [:] : ["list": model.songList])
        }
        .task(id: "\(model.musicAccount ?? "")|\(model.musicVersion)") {
            letters = await musicLetters(model.musicAccount, "songs")
        }
    }

    private var emptyText: String {
        switch model.songList {
        case "favorites": return "No favorite songs yet."
        case "recentlyPlayed", "mostPlayed": return "Nothing played yet."
        default: return "Nothing here yet."
        }
    }
}

/// A song as a cover with its name and artists, and its menu. The one playing in semibold.
struct SongCard: View {
    @EnvironmentObject var model: AppModel
    let song: JSON
    let play: () -> Void

    var body: some View {
        let current = model.song?.id == song.id
        VStack(alignment: .leading, spacing: 0) {
            Button(action: play) {
                MusicCover(url: song.image)
                    .overlay(alignment: .bottomTrailing) {
                        if current {
                            Image(systemName: model.playing ? "speaker.wave.2.fill" : "speaker.fill")
                                .font(.system(size: 12, weight: .bold)).foregroundStyle(G.onAccent)
                                .frame(width: 28, height: 28).background(Circle().fill(G.accent)).padding(8)
                        }
                    }
                    .hoverLift()
            }
            .buttonStyle(PressStyle(scale: 0.97))
            HStack(alignment: .top, spacing: 0) {
                VStack(alignment: .leading, spacing: 1) {
                    Text(song.s("name")).font(.bodyMedium).fontWeight(current ? .semibold : nil).foregroundStyle(G.text).lineLimit(1)
                    Text(song.artistLine).font(.bodySmall).foregroundStyle(G.dim).lineLimit(1)
                }
                .padding(.top, 6)
                .frame(maxWidth: .infinity, alignment: .leading)
                .contentShape(Rectangle())
                .onTapGesture(perform: play)
                MoreButton { model.songMenu(song, showAlbum: true) }
                    .padding(.top, 2)
            }
        }
        .contextMenu { EntriesMenu(entries: model.songMenu(song, showAlbum: true)) }
        .help(song.s("name"))
    }
}

struct AlbumsSection: View {
    @EnvironmentObject var model: AppModel
    @StateObject private var list = MusicListModel("music.albums")
    @State private var letters: [(String, Int)] = []

    var body: some View {
        let query = model.musicQuery.trimmingCharacters(in: .whitespaces)
        VStack(spacing: 0) {
            CountLine(total: list.total, one: "album", many: "albums")
            ListStatus(list: list, query: query, empty: "Nothing here yet.")
            MusicGrid(list: list, letters: query.isEmpty ? letters : [], spacing: 12) { _, album in
                AlbumCard(album: album) { model.open(.album(album.id)) }
                    .contextMenu {
                        Button("Play") { model.playMusic(["albumId": album.id]) }
                        Button("Shuffle") { model.playMusic(["albumId": album.id], shuffle: true) }
                        Button("Add to queue") { model.addToQueue(["albumId": album.id], next: false) }
                    }
            }
        }
        .task(id: "\(model.musicAccount ?? "")|\(query)|\(model.musicVersion)") {
            if !query.isEmpty { try? await Task.sleep(nanoseconds: 300_000_000) }
            guard !Task.isCancelled, let account = model.musicAccount else { return }
            await list.show(account: account, query: query, version: model.musicVersion, sortBy: "name")
        }
        .task(id: "\(model.musicAccount ?? "")|\(model.musicVersion)") {
            letters = await musicLetters(model.musicAccount, "albums")
        }
    }
}

struct ArtistsSection: View {
    @EnvironmentObject var model: AppModel
    @StateObject private var list = MusicListModel("music.artists")
    @State private var letters: [(String, Int)] = []

    var body: some View {
        let query = model.musicQuery.trimmingCharacters(in: .whitespaces)
        VStack(spacing: 0) {
            CountLine(total: list.total, one: "artist", many: "artists")
            ListStatus(list: list, query: query, empty: "Nothing here yet.")
            MusicGrid(list: list, letters: query.isEmpty ? letters : []) { _, artist in
                ArtistCard(artist: artist) { model.open(.artist(artist.id)) }
            }
        }
        .task(id: "\(model.musicAccount ?? "")|\(query)|\(model.musicVersion)") {
            if !query.isEmpty { try? await Task.sleep(nanoseconds: 300_000_000) }
            guard !Task.isCancelled, let account = model.musicAccount else { return }
            await list.show(account: account, query: query, version: model.musicVersion)
        }
        .task(id: "\(model.musicAccount ?? "")|\(model.musicVersion)") {
            letters = await musicLetters(model.musicAccount, "artists")
        }
    }
}

/// An artist: their photo in a rounded square, like the albums, and their name.
struct ArtistCard: View {
    let artist: JSON
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            VStack(alignment: .leading, spacing: 0) {
                MusicCover(url: artist.image, person: true).hoverLift()
                Text(artist.s("name")).font(.bodyMedium).foregroundStyle(G.text).lineLimit(1)
                    .frame(maxWidth: .infinity, alignment: .leading).padding(.top, 6)
            }
        }
        .buttonStyle(PressStyle(scale: 0.97))
        .help(artist.s("name"))
    }
}

// ---------------------------------------------------------------- Playlists, Genres

struct PlaylistsSection: View {
    @EnvironmentObject var model: AppModel
    @StateObject private var list = MusicListModel("music.playlists")
    @State private var letters: [(String, Int)] = []

    var body: some View {
        let query = model.musicQuery.trimmingCharacters(in: .whitespaces)
        let marks = query.isEmpty ? letters : []
        VStack(spacing: 0) {
            // The DJ's playlists count too.
            CountLine(total: max(0, list.total) + list.dj.count, one: "playlist", many: "playlists")
            ListStatus(list: list, query: query, empty: "No playlists yet. Add songs to one from a song's menu, or ask the DJ for one on For You.")
            ScrollViewReader { proxy in
                PageScroll {
                    LazyVStack(spacing: 0) {
                        // The playlists the DJ made from a sentence head the list, newest first.
                        if !list.dj.isEmpty {
                            PlaylistGroupTitle(text: "Made by the DJ")
                            ForEach(Array(list.dj.enumerated()), id: \.offset) { _, p in
                                DjPlaylistRow(playlist: p) { model.open(.mix(djMix(p))) }
                            }
                            if !list.items.isEmpty { PlaylistGroupTitle(text: "On your server").padding(.top, 10) }
                        }
                        ForEach(Array(list.items.enumerated()), id: \.offset) { i, p in
                            PlaylistRow(playlist: p) { model.open(.playlist(p.id, p.s("name"))) }
                                .id(i)
                                .onAppear {
                                    if i >= list.items.count - 40 && list.canLoadMore { Task { await list.load() } }
                                }
                        }
                        if list.loading { Spinner() }
                        BottomRoom()
                    }
                    .padding(.trailing, marks.count > 1 ? 30 : 0)
                }
                .overlay(alignment: .trailing) {
                    if marks.count > 1 {
                        LetterScrubber(letters: marks) { start in
                            Task {
                                await list.loadThrough(start)
                                proxy.scrollTo(min(start, max(0, list.items.count - 1)), anchor: .top)
                            }
                        }
                        .padding(.top, 4).padding(.bottom, G.bottomRoom + (model.song != nil ? G.miniRoom : 0))
                    }
                }
            }
        }
        .task(id: "\(model.musicAccount ?? "")|\(query)|\(model.musicVersion)") {
            if !query.isEmpty { try? await Task.sleep(nanoseconds: 300_000_000) }
            guard !Task.isCancelled, let account = model.musicAccount else { return }
            await list.show(account: account, query: query, version: model.musicVersion)
        }
        .task(id: "\(model.musicAccount ?? "")|\(model.musicVersion)") {
            letters = await musicLetters(model.musicAccount, "playlists")
        }
    }
}

/// A heading inside the Playlists list ("Made by the DJ", "On your server").
struct PlaylistGroupTitle: View {
    let text: String

    var body: some View {
        Text(text).font(.titleMedium).foregroundStyle(G.text)
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(.horizontal, 16).padding(.top, 4).padding(.bottom, 4)
    }
}

/// A playlist the DJ made, as the page its mix card opens (the same as from For You).
func djMix(_ p: JSON) -> MixRef {
    var mix = promptMix(["id": p.id, "title": p.s("name"), "summary": p.s("summary"), "text": p.s("text"), "count": p.i("childCount")])
    mix["covers"] = p["covers"] as? [String] ?? []
    return MixRef(mix: mix, fetch: "music.prompt.songs")
}

/// A playlist the DJ made: four of its covers in a square (as its mix card), its name, how many songs and how long.
struct DjPlaylistRow: View {
    let playlist: JSON
    let action: () -> Void
    @State private var hovering = false

    var body: some View {
        let covers = playlist["covers"] as? [String] ?? []
        HStack(spacing: 14) {
            Group {
                if covers.count >= 4 {
                    VStack(spacing: 0) {
                        ForEach(0..<2, id: \.self) { row in
                            HStack(spacing: 0) {
                                ForEach(0..<2, id: \.self) { col in
                                    MusicCover(url: URL(string: covers[row * 2 + col]), size: 26, corner: 0)
                                }
                            }
                        }
                    }
                    .frame(width: 52, height: 52)
                    .clipShape(RoundedRectangle(cornerRadius: 6, style: .continuous))
                } else {
                    MusicCover(url: URL(string: covers.first ?? ""), size: 52)
                }
            }
            VStack(alignment: .leading, spacing: 2) {
                Text(playlist.s("name")).font(.titleSmall).foregroundStyle(G.text).lineLimit(1)
                Text(songCount(playlist.i("childCount"), playlist.d("runtimeMs"))).font(.bodySmall).foregroundStyle(G.dim)
            }
            Spacer()
            Image(systemName: "chevron.right").font(.system(size: 12, weight: .semibold)).foregroundStyle(G.dim.opacity(hovering ? 1 : 0))
        }
        .padding(.horizontal, 16).padding(.vertical, 8)
        .background(RoundedRectangle(cornerRadius: 14, style: .continuous).fill(Color.white.opacity(hovering ? 0.06 : 0)).padding(.horizontal, 6))
        .contentShape(Rectangle())
        .onHover { hovering = $0 }
        .onTapGesture(perform: action)
    }
}

struct PlaylistRow: View {
    let playlist: JSON
    let action: () -> Void
    @State private var hovering = false

    var body: some View {
        HStack(spacing: 14) {
            MusicCover(url: playlist.image, size: 52)
            VStack(alignment: .leading, spacing: 2) {
                Text(playlist.s("name")).font(.titleSmall).foregroundStyle(G.text).lineLimit(1)
                Text(songCount(playlist.i("childCount"), playlist.d("runtimeMs"))).font(.bodySmall).foregroundStyle(G.dim)
            }
            Spacer()
            Image(systemName: "chevron.right").font(.system(size: 12, weight: .semibold)).foregroundStyle(G.dim.opacity(hovering ? 1 : 0))
        }
        .padding(.horizontal, 16).padding(.vertical, 8)
        .background(RoundedRectangle(cornerRadius: 14, style: .continuous).fill(Color.white.opacity(hovering ? 0.06 : 0)).padding(.horizontal, 6))
        .contentShape(Rectangle())
        .onHover { hovering = $0 }
        .onTapGesture(perform: action)
    }
}

struct GenresSection: View {
    @EnvironmentObject var model: AppModel
    @Environment(\.pageWidth) private var pageWidth
    @State private var genres: [JSON]?
    /// Artists you like or might like (music.genreArtists): a different set every four hours on the clock.
    @State private var faces: JSON = [:]

    var body: some View {
        let q = model.musicQuery.trimmingCharacters(in: .whitespaces)
        let shown = (genres ?? []).filter { q.isEmpty || $0.s("name").localizedCaseInsensitiveContains(q) }
            .sorted { $0.s("name").lowercased() < $1.s("name").lowercased() }
        let letters = genreLetters(shown)
        let forYou = faces.a("artists")
        let byGenre = faces.o("genres")
        VStack(spacing: 0) {
            if genres != nil && !shown.isEmpty {
                CountLine(total: shown.count, one: "genre", many: "genres")
            }
            if genres == nil {
                Spinner()
                Spacer()
            } else if shown.isEmpty {
                Note(q.isEmpty ? "No genres yet. They come with the next copy of the library." : "No genre matches “\(q)”.")
                Spacer()
            } else {
                ScrollViewReader { proxy in
                    PageScroll {
                        VStack(alignment: .leading, spacing: 0) {
                            if q.isEmpty && !forYou.isEmpty {
                                ArtistsForYou(artists: forYou, nextHour: faces["nextHour"] == nil ? -1 : faces.i("nextHour"))
                                    .padding(.horizontal, -16)
                                    .padding(.bottom, 6)
                            }
                            LazyVGrid(columns: [GridItem(.adaptive(minimum: 170 * artScale(pageWidth)), spacing: 10)], spacing: 10) {
                                ForEach(Array(shown.enumerated()), id: \.offset) { i, g in
                                    GenreTile(genre: g, face: byGenre.a(g.id).first) { model.open(.genre(g.id, g.s("name"))) }
                                        .id("genre\(i)")
                                }
                            }
                            BottomRoom()
                        }
                        .padding(.leading, 16).padding(.trailing, letters.count > 1 ? 34 : 16).padding(.top, 4)
                    }
                    .overlay(alignment: .trailing) {
                        if letters.count > 1 {
                            LetterScrubber(letters: letters) { at in proxy.scrollTo("genre\(at)", anchor: .top) }
                                .padding(.top, 4).padding(.bottom, G.bottomRoom + (model.song != nil ? G.miniRoom : 0))
                        }
                    }
                }
            }
        }
        .task(id: "\(model.musicAccount ?? "")|\(model.musicVersion)|\(model.genreVersion)") {
            guard let account = model.musicAccount else { return }
            genres = (try? await Core.shared.obj("music.genres", ["accountId": account]))?.a("genres") ?? []
        }
        .task(id: "\(model.musicAccount ?? "")|\(model.musicVersion)") {
            // The artists change at midnight, 4, 8, noon, 4 pm and 8 pm: asked again when the next set is due.
            while !Task.isCancelled {
                guard let account = model.musicAccount else { return }
                if let r = try? await Core.shared.obj("music.genreArtists", ["accountId": account]) { faces = r }
                let due = faces.d("next") - Date().timeIntervalSince1970
                let wait = due > 0 ? due + 2 : 15 * 60
                try? await Task.sleep(nanoseconds: UInt64(min(wait, 4 * 3600) * 1_000_000_000))
            }
        }
    }

    private func genreLetters(_ list: [JSON]) -> [(String, Int)] {
        var seen: [(String, Int)] = []
        for (i, g) in list.enumerated() {
            let c = g.s("name").uppercased().first.map { String($0) } ?? "#"
            let letter = c >= "A" && c <= "Z" ? c : "#"
            if !seen.contains(where: { $0.0 == letter }) { seen.append((letter, i)) }
        }
        return seen
    }
}

/// A genre as its gradient with its name, and one of its artists you like or might like tilted in the corner (a
/// different one every four hours).
struct GenreTile: View {
    let genre: JSON
    var face: JSON?
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            VStack(alignment: .leading, spacing: 2) {
                Text(genre.s("name")).font(.titleMedium).fontWeight(.bold).foregroundStyle(.white).lineLimit(2)
                Spacer(minLength: 4)
                Text("\(genre.i("songs")) songs · \(genre.i("albums")) albums").font(.bodySmall).foregroundStyle(.white.opacity(0.8))
            }
            .padding(.trailing, face == nil ? 0 : 56)
            .frame(maxWidth: .infinity, minHeight: 76, alignment: .topLeading)
            .padding(14)
            .background(LinearGradient(colors: [Color(hex: genre.s("c1").isEmpty ? "#7B4397" : genre.s("c1")),
                                                Color(hex: genre.s("c2").isEmpty ? "#DC2430" : genre.s("c2"))],
                                       startPoint: .topLeading, endPoint: .bottomTrailing))
            .overlay(alignment: .bottomTrailing) {
                if let face {
                    // Tilted in the corner, partly off the card, like the genre cards in other music apps.
                    MusicCover(url: URL(string: face.s("image")), size: 78, person: true, corner: 8)
                        .shadow(color: .black.opacity(0.35), radius: 6, x: 0, y: 3)
                        .rotationEffect(.degrees(22))
                        .offset(x: 16, y: 12)
                        .allowsHitTesting(false)
                        .help(face.s("name"))
                }
            }
            .clipShape(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
            .hoverLift(1.03)
        }
        .buttonStyle(PressStyle(scale: 0.97))
    }
}

/// "Artists for you" on the Genres section: artists you like or might like, a new set every four hours, with why
/// each is there.
struct ArtistsForYou: View {
    @EnvironmentObject var model: AppModel
    let artists: [JSON]
    /// When the next set comes (0, 4, 8, 12, 16 or 20), or -1.
    let nextHour: Int

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            HStack(alignment: .firstTextBaseline, spacing: 8) {
                Text("Artists for you").font(.titleMedium).foregroundStyle(G.text)
                if nextHour >= 0 {
                    Text("New set at \(hourName(nextHour))").font(.bodySmall).foregroundStyle(G.dim)
                }
                Spacer()
            }
            .padding(.horizontal, 16).padding(.top, 8).padding(.bottom, 2)
            SideRow(count: artists.count, cardWidth: 128) { i, w in
                ArtistFace(artist: artists[i], width: w)
            }
        }
    }
}

/// An artist from the core's suggestions: their picture in a rounded square, their name, and why (opens the
/// artist when the library has them).
struct ArtistFace: View {
    @EnvironmentObject var model: AppModel
    let artist: JSON
    var width: CGFloat?
    var line: String?

    var body: some View {
        Button {
            if !artist.id.isEmpty { model.open(.artist(artist.id)) }
        } label: {
            VStack(alignment: .leading, spacing: 0) {
                MusicCover(url: URL(string: artist.s("image")), person: true).hoverLift()
                Text(artist.s("name")).font(.bodyMedium).foregroundStyle(G.text).lineLimit(1)
                    .frame(maxWidth: .infinity, alignment: .leading).padding(.top, 6)
                let sub = line ?? artist.s("why")
                if !sub.isEmpty {
                    Text(sub).font(.bodySmall).foregroundStyle(G.dim).lineLimit(2)
                        .frame(maxWidth: .infinity, alignment: .leading)
                }
            }
            .frame(width: width)
        }
        .buttonStyle(PressStyle(scale: 0.97))
        .help(artist.s("name"))
    }
}

/// "12 AM", "9 AM", "4 PM".
func hourName(_ h: Int) -> String {
    let hour = ((h % 24) + 24) % 24
    if hour == 0 { return "12 AM" }
    if hour == 12 { return "noon" }
    return hour < 12 ? "\(hour) AM" : "\(hour - 12) PM"
}

// ---------------------------------------------------------------- For You

/// For You: the DJ (a set, or a playlist from a sentence), the mixes made from what you play, Sonic Adventure.
struct ForYouSection: View {
    @EnvironmentObject var model: AppModel
    @State private var mixes: [JSON]?
    @State private var error: String?
    @State private var loadedFor = ""

    var body: some View {
        PageScroll {
            LazyVStack(alignment: .leading, spacing: 0) {
                if let mixes {
                    DjCard()
                    let made = mixes.filter { !["mood", "decade"].contains($0.s("kind")) }
                    let moods = mixes.filter { $0.s("kind") == "mood" }
                    let decades = mixes.filter { $0.s("kind") == "decade" }
                    if !made.isEmpty { MixRow(title: "Made for you", mixes: made) }
                    if !moods.isEmpty { MixRow(title: "Moods", mixes: moods) }
                    if !decades.isEmpty { MixRow(title: "Decades", mixes: decades) }
                    AdventureCard()
                    Button { model.open(.stats("taste")) } label: {
                        Text("Your taste profile").font(.labelLarge).foregroundStyle(G.accent)
                            .padding(.horizontal, 16).padding(.vertical, 10)
                    }
                    .buttonStyle(PressStyle(scale: 0.98))
                    .hoverGlow()
                    if mixes.isEmpty { Note("Mixes appear here as the library copies and you listen.") }
                } else if let error {
                    Note(error, error: true)
                } else {
                    Spinner()
                }
                BottomRoom()
            }
        }
        .task(id: "\(model.musicAccount ?? "")|\(model.musicVersion)") { await load() }
    }

    /// Once per copy of the library and four-hour slot.
    private func load() async {
        guard let account = model.musicAccount else { return }
        let key = "\(account)|\(model.musicVersion)|\(Int(Date().timeIntervalSince1970) / (4 * 3600))"
        guard key != loadedFor || mixes == nil else { return }
        loadedFor = key
        do {
            mixes = try await Core.shared.obj("music.forYou", ["accountId": account]).a("mixes")
            error = nil
        } catch {
            self.error = error.localizedDescription
        }
    }
}

/// The DJ, one card in the theme's own DJ colours (gradients.dj): start or stop a set for right now, blended on the
/// beat with someone talking you through it; or ask the DJ for a playlist in a sentence. The playlists it made
/// before are under the card.
struct DjCard: View {
    @EnvironmentObject var model: AppModel
    @State private var text = ""
    @State private var busy = false
    @State private var problem = ""
    @State private var made: [JSON] = []
    @FocusState private var typing: Bool

    var body: some View {
        let on = model.music.b("dj")
        let shape = RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous)
        VStack(alignment: .leading, spacing: 0) {
            VStack(alignment: .leading, spacing: 14) {
                HStack(spacing: 14) {
                    Image(systemName: on ? "waveform" : "headphones").font(.system(size: 19, weight: .semibold)).foregroundStyle(.white)
                        .frame(width: 44, height: 44)
                        .background(Circle().fill(Color.white.opacity(0.18)))
                        .overlay(GlassEdge(shape: Circle(), strength: 0.8))
                    VStack(alignment: .leading, spacing: 2) {
                        Text(on ? "DJ is on" : "DJ").font(.titleMedium).foregroundStyle(.white)
                        Text(on ? "Playing a set for right now. Stop whenever you like."
                             : "A set for right now, blended on the beat, with someone talking you through it")
                            .font(.bodySmall).foregroundStyle(.white.opacity(0.8)).multilineTextAlignment(.leading)
                            .fixedSize(horizontal: false, vertical: true)
                    }
                    Spacer(minLength: 8)
                    Button {
                        guard let account = model.musicAccount else { return }
                        model.command("music.dj", ["accountId": account, "on": !on])
                    } label: {
                        Text(on ? "Stop" : "Start").font(.labelLarge).fontWeight(.semibold).foregroundStyle(.white)
                            .padding(.horizontal, 20).frame(height: 36)
                            .glassLens(Capsule())
                    }
                    .buttonStyle(PressStyle())
                    .hoverGlow()
                    .help(on ? "Stop the DJ" : "Start the DJ")
                }
                // Or ask the DJ for a playlist.
                HStack(spacing: 8) {
                    HStack(spacing: 8) {
                        Image(systemName: "sparkles").font(.system(size: 14, weight: .semibold)).foregroundStyle(.white.opacity(0.85))
                        TextField("", text: $text, prompt: Text("Describe a playlist, like chill 90s hip hop for studying")
                            .foregroundColor(Color.white.opacity(0.6)))
                            .textFieldStyle(.plain)
                            .font(.bodyMedium)
                            .foregroundStyle(.white)
                            .focused($typing)
                            .focusEffectDisabled()
                            .onSubmit(make)
                    }
                    .padding(.horizontal, 16).frame(height: 42)
                    .background(Capsule().fill(Color.white.opacity(typing ? 0.2 : 0.14)))
                    .overlay(Capsule().strokeBorder(Color.white.opacity(typing ? 0.5 : 0.18), lineWidth: 1))
                    .contentShape(Capsule())
                    .onTapGesture { typing = true }
                    WhitePill(text: "Make", busy: busy, height: 42, action: make)
                        .disabled(text.trimmingCharacters(in: .whitespaces).isEmpty || busy)
                }
                if !problem.isEmpty {
                    Text(problem).font(.bodySmall).foregroundStyle(.white).padding(.horizontal, 4)
                }
            }
            .padding(18)
            .background {
                // The theme's DJ colours, a little see-through so the backdrop glows through as through glass.
                LinearGradient(colors: model.djColors, startPoint: .topLeading, endPoint: .bottomTrailing).opacity(0.78)
            }
            .glassCard(shape, fill: 0.04)
            .padding(.horizontal, 16).padding(.vertical, 8)
            if !made.isEmpty {
                SectionHeader("Made by the DJ")
                SideRow(count: made.count, cardWidth: 170) { i, w in
                    MixCard(mix: promptMix(made[i]), width: w) {
                        model.open(.mix(MixRef(mix: promptMix(made[i]), fetch: "music.prompt.songs")))
                    }
                }
            }
        }
        .animation(.easeOut(duration: 0.2), value: on)
        .task(id: "\(model.musicAccount ?? "")|\(model.musicVersion)") { await loadMade() }
    }

    private func loadMade() async {
        guard let account = model.musicAccount else { return }
        made = (try? await Core.shared.obj("music.prompts", ["accountId": account]))?.a("prompts") ?? []
    }

    private func make() {
        let t = text.trimmingCharacters(in: .whitespaces)
        guard !t.isEmpty, !busy, let account = model.musicAccount else { return }
        busy = true
        problem = ""
        Task {
            do {
                var r = try await Core.shared.obj("music.prompt", ["accountId": account, "text": t])
                let songs = r.a("songs")
                if songs.isEmpty {
                    problem = "Nothing in your library fits that yet. Try other words."
                } else {
                    text = ""
                    r["text"] = t
                    model.open(.mix(MixRef(mix: promptMix(r, songs: songs), fetch: "music.prompt.songs")))
                    // Playlists lists it too.
                    model.musicVersion += 1
                    await loadMade()
                }
            } catch {
                problem = error.localizedDescription
            }
            busy = false
        }
    }
}

/// A row of mixes under a heading.
struct MixRow: View {
    @EnvironmentObject var model: AppModel
    let title: String
    let mixes: [JSON]
    var fetch = "music.mix"

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            SectionHeader(title)
            SideRow(count: mixes.count, cardWidth: 170) { i, w in
                MixCard(mix: mixes[i], width: w) { model.open(.mix(MixRef(mix: mixes[i], fetch: fetch))) }
            }
        }
    }
}

/// A mix: four of its covers in a square, or its colours with its name; its name and what it is under it.
struct MixCard: View {
    let mix: JSON
    var width: CGFloat?
    var action: (() -> Void)?

    var body: some View {
        let content = VStack(alignment: .leading, spacing: 0) {
            MixArt(mix: mix)
                .hoverLift(action == nil ? 1 : 1.05)
            Text(mix.s("title")).font(.bodyMedium).fontWeight(.semibold).foregroundStyle(G.text).lineLimit(2)
                .frame(maxWidth: .infinity, alignment: .leading).padding(.top, 6)
            if !mix.s("subtitle").isEmpty {
                Text(mix.s("subtitle")).font(.bodySmall).foregroundStyle(G.dim).lineLimit(2)
                    .frame(maxWidth: .infinity, alignment: .leading)
            }
        }
        .frame(width: width)
        if let action {
            Button(action: action) { content }.buttonStyle(PressStyle(scale: 0.97))
        } else {
            content
        }
    }
}

struct MixArt: View {
    let mix: JSON

    var body: some View {
        let covers = (mix["covers"] as? [String] ?? []).filter { !$0.isEmpty }
        Color.clear
            .aspectRatio(1, contentMode: .fit)
            .overlay {
                if !mix.s("c1").isEmpty {
                    ZStack(alignment: .bottomLeading) {
                        LinearGradient(colors: [Color(hex: mix.s("c1")), Color(hex: mix.s("c2").isEmpty ? mix.s("c1") : mix.s("c2"))],
                                       startPoint: .topLeading, endPoint: .bottomTrailing)
                        Text(mix.s("title").replacingOccurrences(of: " Mix", with: "")).font(.titleLarge).foregroundStyle(.white)
                            .lineLimit(3).padding(12)
                    }
                } else if covers.count >= 4 {
                    // Square tiles: only the card's outer corners are round.
                    VStack(spacing: 0) {
                        HStack(spacing: 0) {
                            RemoteImage(url: URL(string: covers[0]), placeholder: "music.note")
                            RemoteImage(url: URL(string: covers[1]), placeholder: "music.note")
                        }
                        HStack(spacing: 0) {
                            RemoteImage(url: URL(string: covers[2]), placeholder: "music.note")
                            RemoteImage(url: URL(string: covers[3]), placeholder: "music.note")
                        }
                    }
                } else {
                    RemoteImage(url: URL(string: covers.first ?? ""), placeholder: "music.note")
                }
            }
            .clipShape(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
    }
}

/// The colours a playlist from a sentence gets, from its words.
let promptGradients: [(String, String)] = [("#7B4397", "#DC2430"), ("#1D976C", "#93F9B9"), ("#4568DC", "#B06AB3"),
                                           ("#FF512F", "#DD2476"), ("#0F2027", "#2C5364"), ("#EE9CA7", "#FFDDE1")]

func promptMix(_ p: JSON, songs: [JSON]? = nil) -> JSON {
    var h: UInt32 = 5381
    for u in p.s("text").unicodeScalars { h = (h &* 33) &+ u.value }
    let (c1, c2) = promptGradients[Int(h % UInt32(promptGradients.count))]
    var mix: JSON = ["id": p.id, "title": p.s("title"), "subtitle": p.s("summary"), "c1": c1, "c2": c2]
    if let songs {
        mix["covers"] = songs.prefix(4).map { $0.o("images").s("primary") }
        mix["count"] = songs.count
    } else {
        mix["count"] = p.i("count")
    }
    return mix
}

/// The card that opens Sonic Adventure.
struct AdventureCard: View {
    @EnvironmentObject var model: AppModel

    var body: some View {
        Button { model.open(.adventure) } label: {
            HStack(spacing: 12) {
                Image(systemName: "safari").font(.system(size: 24)).foregroundStyle(G.accent)
                VStack(alignment: .leading, spacing: 2) {
                    Text("Sonic Adventure").font(.titleMedium).foregroundStyle(G.text)
                    Text("Pick two songs. The music travels from one to the other, a little at a time.")
                        .font(.bodySmall).foregroundStyle(G.dim).multilineTextAlignment(.leading)
                }
                Spacer()
            }
            .padding(16)
            .glassCard(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
        }
        .buttonStyle(PressStyle(scale: 0.98))
        .hoverGlow()
        .padding(.horizontal, 16).padding(.vertical, 8)
    }
}

// ---------------------------------------------------------------- Local

/// Songs saved on this Mac, from folders picked in the system's folder picker (only those are read). They play
/// through the same player as the server's songs, file by file.
struct LocalSection: View {
    @EnvironmentObject var model: AppModel
    @State private var folders: [String] = []
    @State private var songs: [JSON]?
    @State private var picking = false

    var body: some View {
        let q = model.musicQuery.trimmingCharacters(in: .whitespaces).lowercased()
        let all = songs ?? []
        let shown = q.isEmpty ? all : all.filter {
            $0.s("title").lowercased().contains(q) || $0.s("artist").lowercased().contains(q) || $0.s("album").lowercased().contains(q)
        }
        PageScroll {
            LazyVStack(alignment: .leading, spacing: 0) {
                if folders.isEmpty {
                    VStack(alignment: .leading, spacing: 0) {
                        Image(systemName: "music.note.house.fill").font(.system(size: 28)).foregroundStyle(G.accent)
                        Text("Music on this Mac").font(.titleMedium).foregroundStyle(G.text).padding(.top, 10)
                        Text("Play the songs saved on this Mac alongside your server's. Finstack only reads the folders you pick, nothing else on this Mac.")
                            .font(.bodySmall).foregroundStyle(G.dim).padding(.top, 4).padding(.bottom, 12)
                            .fixedSize(horizontal: false, vertical: true)
                        WhitePill(text: "Add my music", icon: "folder.badge.plus") { picking = true }
                    }
                    .padding(18)
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .glassCard(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
                    .padding(16)
                } else {
                    HStack(spacing: 10) {
                        PlayShuffle(onPlay: { play(shown, 0, shuffle: false) }, onShuffle: { play(shown, 0, shuffle: true) })
                        Spacer()
                        GlassPill(text: "Add a folder", icon: "folder.badge.plus") { picking = true }
                    }
                    .padding(16)
                    ScrollView(.horizontal, showsIndicators: false) {
                        HStack(spacing: 8) {
                            ForEach(folders, id: \.self) { f in
                                HStack(spacing: 6) {
                                    Image(systemName: "folder.fill").font(.system(size: 11))
                                    Text(URL(fileURLWithPath: f).lastPathComponent).font(.labelMedium).lineLimit(1)
                                    Button { remove(f) } label: { Image(systemName: "xmark").font(.system(size: 9, weight: .bold)) }
                                        .buttonStyle(PressStyle()).help("Stop reading this folder")
                                }
                                .foregroundStyle(G.dim)
                                .padding(.horizontal, 12).padding(.vertical, 6)
                                .glassCard(Capsule())
                                .help(f)
                            }
                        }
                        .padding(.horizontal, 16)
                    }
                    .padding(.bottom, 6)
                    if songs == nil {
                        Spinner()
                    } else if all.isEmpty {
                        Note("There are no songs in those folders.")
                    } else if shown.isEmpty {
                        Note("Nothing matches “\(q)”.")
                    }
                    ForEach(Array(shown.enumerated()), id: \.offset) { i, s in
                        LocalSongRow(song: s) { play(shown, i, shuffle: false) }
                    }
                }
                BottomRoom()
            }
        }
        .onAppear {
            folders = Core.shared.callNow("settings.get", ["key": "local.folders", "default": []]) as? [String] ?? []
            if songs == nil { scan() }
        }
        .fileImporter(isPresented: $picking, allowedContentTypes: [.folder], allowsMultipleSelection: true) { result in
            if case .success(let urls) = result {
                for u in urls where !folders.contains(u.path) { folders.append(u.path) }
                _ = Core.shared.callNow("settings.set", ["key": "local.folders", "value": folders])
                scan()
            }
        }
    }

    private func remove(_ folder: String) {
        folders.removeAll { $0 == folder }
        _ = Core.shared.callNow("settings.set", ["key": "local.folders", "value": folders])
        scan()
    }

    private func scan() {
        let list = folders
        songs = nil
        Task {
            let found = await Task.detached(priority: .userInitiated) { LocalSection.read(list) }.value
            songs = found
        }
    }

    /// The songs in the folders, by title (a name like "Artist - Title" is split; a leading track number dropped).
    nonisolated static func read(_ folders: [String]) -> [JSON] {
        let kinds: Set<String> = ["mp3", "flac", "m4a", "aac", "ogg", "opus", "wav", "alac", "aiff", "aif"]
        var out: [JSON] = []
        for folder in folders {
            guard let e = FileManager.default.enumerator(at: URL(fileURLWithPath: folder), includingPropertiesForKeys: nil,
                                                         options: [.skipsHiddenFiles]) else { continue }
            for case let url as URL in e where kinds.contains(url.pathExtension.lowercased()) {
                var title = url.deletingPathExtension().lastPathComponent
                var artist = url.deletingLastPathComponent().deletingLastPathComponent().lastPathComponent
                if let r = title.range(of: " - ") {
                    artist = String(title[..<r.lowerBound])
                    title = String(title[r.upperBound...])
                }
                title = title.replacingOccurrences(of: "^\\d+[ .\\-_]+", with: "", options: .regularExpression)
                out.append(["id": String(out.count + 1), "title": title, "artist": artist,
                            "album": url.deletingLastPathComponent().lastPathComponent, "durationMs": 0, "path": url.path])
                if out.count >= 20000 { break }
            }
        }
        return out.sorted { $0.s("title").localizedCaseInsensitiveCompare($1.s("title")) == .orderedAscending }
    }

    private func play(_ list: [JSON], _ start: Int, shuffle: Bool) {
        guard !list.isEmpty else { return }
        model.command("music.local.play", ["songs": list, "start": start, "shuffle": shuffle], thenQueue: true)
    }
}

struct LocalSongRow: View {
    let song: JSON
    let play: () -> Void
    @State private var hovering = false

    var body: some View {
        HStack(spacing: 12) {
            Image(systemName: hovering ? "play.fill" : "music.note").font(.system(size: 15)).foregroundStyle(G.dim)
                .frame(width: 44, height: 44)
                .background(RoundedRectangle(cornerRadius: 8, style: .continuous).fill(G.surfaceHigh))
            VStack(alignment: .leading, spacing: 2) {
                Text(song.s("title")).font(.bodyLarge).foregroundStyle(G.text).lineLimit(1)
                Text([song.s("artist"), song.s("album")].filter { !$0.isEmpty }.joined(separator: " · "))
                    .font(.bodySmall).foregroundStyle(G.dim).lineLimit(1)
            }
            Spacer()
        }
        .padding(.horizontal, 16).padding(.vertical, 6)
        .background(RoundedRectangle(cornerRadius: 12, style: .continuous).fill(Color.white.opacity(hovering ? 0.06 : 0)).padding(.horizontal, 6))
        .contentShape(Rectangle())
        .onHover { hovering = $0 }
        .onTapGesture(perform: play)
    }
}

// ---------------------------------------------------------------- Radio

/// Internet radio: your stations, then the most listened to, or what the search finds (radio-browser.info).
struct RadioSection: View {
    @EnvironmentObject var model: AppModel
    @State private var favorites: [JSON] = []
    @State private var found: [JSON]?
    @State private var error: String?

    var body: some View {
        let q = model.musicQuery.trimmingCharacters(in: .whitespaces)
        let favIds = Set(favorites.map { $0.id })
        PageScroll {
            LazyVStack(alignment: .leading, spacing: 0) {
                if q.isEmpty && !favorites.isEmpty {
                    SectionHeader("Your stations")
                    ForEach(Array(favorites.enumerated()), id: \.offset) { _, s in
                        StationRow(station: s, favorite: true, play: { play(s) }, star: { favorite(s, false) })
                    }
                }
                SectionHeader(q.isEmpty ? "Popular stations" : "Stations")
                if let error { Note(error, error: true) }
                if let found {
                    ForEach(Array(found.enumerated()), id: \.offset) { _, s in
                        let fav = favIds.contains(s.id)
                        StationRow(station: s, favorite: fav, play: { play(s) }, star: { favorite(s, !fav) })
                    }
                } else {
                    Spinner()
                }
                BottomRoom()
            }
        }
        .task {
            favorites = (try? await Core.shared.obj("radio.favorites"))?.a("stations") ?? []
        }
        .task(id: q) {
            if !q.isEmpty { try? await Task.sleep(nanoseconds: 400_000_000) }
            guard !Task.isCancelled else { return }
            do {
                found = try await Core.shared.obj("radio.search", ["query": q, "limit": 60]).a("stations")
                error = nil
            } catch {
                self.error = error.localizedDescription
            }
        }
    }

    private func play(_ station: JSON) {
        model.command("radio.play", ["station": station], thenQueue: true)
    }

    private func favorite(_ station: JSON, _ on: Bool) {
        Task {
            do {
                favorites = try await Core.shared.obj("radio.favorite", ["station": station, "on": on]).a("stations")
            } catch { model.say(error.localizedDescription) }
        }
    }
}

struct StationRow: View {
    @EnvironmentObject var model: AppModel
    let station: JSON
    let favorite: Bool
    let play: () -> Void
    let star: () -> Void
    @State private var hovering = false

    var body: some View {
        let current = model.song?.id == station.id
        HStack(spacing: 12) {
            if station.image != nil {
                MusicCover(url: station.image, size: 48)
            } else {
                Image(systemName: "dot.radiowaves.left.and.right").font(.system(size: 18)).foregroundStyle(G.accent)
                    .frame(width: 48, height: 48)
                    .background(RoundedRectangle(cornerRadius: 6, style: .continuous).fill(G.surfaceHigh))
            }
            VStack(alignment: .leading, spacing: 2) {
                Text(station.s("name")).font(.bodyLarge).fontWeight(current ? .semibold : nil).foregroundStyle(G.text).lineLimit(1)
                if !about.isEmpty { Text(about).font(.bodySmall).foregroundStyle(G.dim).lineLimit(1) }
            }
            Spacer()
            Button(action: star) {
                Image(systemName: favorite ? "star.fill" : "star").font(.system(size: 15, weight: .semibold))
                    .foregroundStyle(favorite ? G.accent : G.dim)
                    .frame(width: 36, height: 36)
                    .contentShape(Circle())
            }
            .buttonStyle(PressStyle())
            .help(favorite ? "Remove from your stations" : "Add to your stations")
        }
        .padding(.leading, 16).padding(.trailing, 10).padding(.vertical, 6)
        .background(RoundedRectangle(cornerRadius: 12, style: .continuous).fill(Color.white.opacity(hovering ? 0.06 : 0)).padding(.horizontal, 6))
        .contentShape(Rectangle())
        .onHover { hovering = $0 }
        .onTapGesture(perform: play)
    }

    private var about: String {
        let tech = [station.s("codec"), station.i("bitrate") > 0 ? "\(station.i("bitrate")) kbps" : ""].filter { !$0.isEmpty }.joined(separator: " ")
        return [station.s("albumArtist"), tech].filter { !$0.isEmpty }.joined(separator: " · ")
    }
}
