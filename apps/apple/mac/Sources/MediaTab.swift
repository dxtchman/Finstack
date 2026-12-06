import AppKit
import SwiftUI

/// The Media tab, laid out as the Music tab is: the search field, the sections under it (Home, then each film and
/// show library by name), and the section's page. Home with words in the search shows what the search finds; a
/// library with words in it finds them in that library.
struct MediaTab: View {
    @EnvironmentObject var model: AppModel

    var body: some View {
        let libraries = model.librariesFor("movies_tv")
        let chips = [ChipItem(id: "home", title: "Home")] + libraries.map { ChipItem(id: "\($0.s("accountId"))/\($0.id)", title: $0.s("name")) }
        let current = chips.contains { $0.id == model.mediaSection } ? model.mediaSection : "home"
        VStack(spacing: 0) {
            GlassSearchField(text: $model.mediaQuery, placeholder: "Search films, shows and people")
            ChipRow(chips: chips, selected: current) { id in
                withAnimation(.easeOut(duration: 0.18)) { model.mediaSection = id }
            }
            SectionStack(ids: chips.map { $0.id }, current: current) { id in
                if id == "home" {
                    MediaHome()
                } else if let library = libraries.first(where: { "\($0.s("accountId"))/\($0.id)" == id }) {
                    LibraryContent(accountId: library.s("accountId"), parentId: library.id, query: model.mediaQuery)
                }
            }
        }
    }
}

/// A tab's sections, one showing: each is made the first time it's chosen, then kept (with where it was scrolled).
struct SectionStack<Content: View>: View {
    @Environment(\.pageActive) private var active
    let ids: [String]
    let current: String
    @ViewBuilder let content: (String) -> Content
    @State private var visited: Set<String> = []

    var body: some View {
        ZStack {
            ForEach(ids, id: \.self) { id in
                if id == current || visited.contains(id) {
                    content(id)
                        .frame(maxWidth: .infinity, maxHeight: .infinity)
                        .opacity(id == current ? 1 : 0)
                        .allowsHitTesting(id == current)
                        .environment(\.pageActive, active && id == current)
                }
            }
        }
        .onAppear { visited.insert(current) }
        .onChange(of: current) { _, c in visited.insert(c) }
    }
}

/// Media's Home: the spotlight, Quick movie, then the rows; what the search finds while there's a search.
struct MediaHome: View {
    @EnvironmentObject var model: AppModel

    var body: some View {
        let query = model.mediaQuery.trimmingCharacters(in: .whitespaces)
        ZStack {
            MediaHomeRows()
                .opacity(query.isEmpty ? 1 : 0)
                .allowsHitTesting(query.isEmpty)
            if !query.isEmpty {
                MediaSearchResults(query: query)
            }
        }
    }
}

struct MediaHomeRows: View {
    @EnvironmentObject var model: AppModel

    var body: some View {
        PageScroll {
            LazyVStack(alignment: .leading, spacing: 0) {
                if !model.homeProblems.isEmpty {
                    ProblemCard(title: model.homeStale ? "Showing what was here last time" : "Some servers didn't answer",
                                lines: model.homeProblems)
                }
                if !model.homeLoaded {
                    ProgressView().controlSize(.regular).tint(G.accent).frame(maxWidth: .infinity).padding(32)
                }
                if model.homeLoaded && !model.homeRows.contains(where: { $0.s("style") == "hero" }) {
                    QuickMovieCard()
                }
                ForEach(Array(model.homeRows.enumerated()), id: \.offset) { _, row in
                    if row.s("style") == "hero" {
                        Spotlight(items: row.a("items"))
                        QuickMovieCard()
                    } else {
                        ItemRow(title: row.s("title"), items: row.a("items"), wide: row.s("style") == "wide") { model.openItem($0) }
                    }
                }
                if model.homeLoaded && model.homeRows.isEmpty && model.librariesFor("movies_tv").isEmpty {
                    Note("Nothing here yet.")
                }
                BottomRoom()
            }
        }
    }
}

/// The spotlight: films and shows with their wide art, turning by themselves every seven seconds (not while the
/// pointer is on it): the title's logo, what it is, a line of what it's about, Play and More.
struct Spotlight: View {
    @EnvironmentObject var model: AppModel
    @Environment(\.pageWidth) private var pageWidth
    @Environment(\.pageActive) private var active
    let items: [JSON]
    @State private var index = 0
    @State private var forward = true
    @State private var hovering = false

    var body: some View {
        let w = max(200, pageWidth - 32)
        let h = min(w / 2.4, 440)
        let shape = RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous)
        if !items.isEmpty {
            VStack(spacing: 0) {
                ZStack {
                    ForEach(Array(items.enumerated()), id: \.offset) { i, item in
                        if i == min(index, items.count - 1) {
                            SpotlightCard(item: item, width: w, height: h)
                                .transition(.asymmetric(insertion: .move(edge: forward ? .trailing : .leading),
                                                        removal: .move(edge: forward ? .leading : .trailing)))
                        }
                    }
                }
                .frame(width: w, height: h)
                .clipShape(shape)
                .background(shape.fill(G.surfaceHigh).shadow(color: .black.opacity(0.45), radius: 16, x: 0, y: 8))
                .overlay(alignment: .leading) {
                    if hovering && items.count > 1 {
                        RowArrow(icon: "chevron.left") { go(index - 1) }.padding(.leading, 14).transition(.opacity)
                    }
                }
                .overlay(alignment: .trailing) {
                    if hovering && items.count > 1 {
                        RowArrow(icon: "chevron.right") { go(index + 1) }.padding(.trailing, 14).transition(.opacity)
                    }
                }
                .animation(.easeOut(duration: 0.15), value: hovering)
                .onHover { hovering = $0 }
                if items.count > 1 {
                    HStack(spacing: 6) {
                        ForEach(0..<items.count, id: \.self) { i in
                            let on = i == index
                            Capsule().fill(G.text.opacity(on ? 0.9 : 0.3))
                                .frame(width: on ? 18 : 6, height: 6)
                                .contentShape(Rectangle().inset(by: -4))
                                .onTapGesture { go(i) }
                        }
                    }
                    .animation(.spring(response: 0.35, dampingFraction: 0.8), value: index)
                    .padding(.top, 10)
                }
            }
            .padding(.horizontal, 16).padding(.top, 4)
            .task(id: index) {
                while !Task.isCancelled {
                    try? await Task.sleep(nanoseconds: 7_000_000_000)
                    if Task.isCancelled { return }
                    if !hovering && active && items.count > 1 {
                        go(index + 1)
                        return
                    }
                }
            }
        }
    }

    private func go(_ i: Int) {
        guard !items.isEmpty else { return }
        let next = (i % items.count + items.count) % items.count
        forward = i > index
        withAnimation(.spring(response: 0.55, dampingFraction: 0.9)) { index = next }
    }
}

struct SpotlightCard: View {
    @EnvironmentObject var model: AppModel
    let item: JSON
    let width: CGFloat
    let height: CGFloat

    var body: some View {
        ZStack(alignment: .bottomLeading) {
            RemoteImage(url: item.backdrop ?? item.wideURL, placeholder: "film")
            LinearGradient(stops: [
                .init(color: .clear, location: 0),
                .init(color: .black.opacity(0.1), location: 0.45),
                .init(color: .black.opacity(0.85), location: 1),
            ], startPoint: .top, endPoint: .bottom)
            VStack(alignment: .leading, spacing: 0) {
                LogoImage(url: item.logo, name: item.s("name"), height: 58, maxWidth: min(420, width * 0.45))
                if !meta.isEmpty {
                    Text(meta).font(.labelLarge).foregroundStyle(.white.opacity(0.8)).padding(.top, 8)
                }
                if !item.s("overview").isEmpty {
                    Text(item.s("overview")).font(.bodyMedium).foregroundStyle(.white.opacity(0.75)).lineLimit(2)
                        .frame(maxWidth: min(620, width * 0.55), alignment: .leading)
                        .padding(.top, 4)
                }
                HStack(spacing: 10) {
                    WhitePill(text: item.userData.i("positionMs") > 0 ? "Resume" : "Play", icon: "play.fill") {
                        if item.s("type") == "movie" { model.watch(item) } else { model.openItem(item) }
                    }
                    Button { model.openItem(item) } label: {
                        Text("More").font(.labelLarge).fontWeight(.semibold).foregroundStyle(.white)
                            .padding(.horizontal, 22).frame(height: 40)
                            .background(Capsule().fill(Color.white.opacity(0.18)))
                            .overlay(Capsule().strokeBorder(Color.white.opacity(0.25), lineWidth: 1))
                            .contentShape(Capsule())
                    }
                    .buttonStyle(PressStyle())
                    .hoverGlow()
                }
                .padding(.top, 14)
            }
            .padding(26)
        }
        .frame(width: width, height: height)
        .contentShape(Rectangle())
        .onTapGesture { model.openItem(item) }
    }

    /// Year · rating · runtime · Series · ★ 7.4
    private var meta: String {
        var parts: [String] = []
        if item.i("year") > 0 { parts.append(String(item.i("year"))) }
        if !item.s("officialRating").isEmpty { parts.append(item.s("officialRating")) }
        let m = item.i("runtimeMs") / 60000
        if m > 0 { parts.append(m >= 60 ? "\(m / 60)h \(m % 60)m" : "\(m)m") }
        if item.s("type") == "series" { parts.append("Series") }
        if item.d("communityRating") > 0 { parts.append(String(format: "★ %.1f", item.d("communityRating"))) }
        return parts.joined(separator: "  ·  ")
    }
}

/// Quick movie: a chat that answers with one film for right now. One question and its answer at a time: a new
/// question replaces both, "Another one" only the answer.
struct QuickMovieCard: View {
    @EnvironmentObject var model: AppModel
    @State private var text = ""
    @State private var busy = false
    @State private var asked: String?
    @State private var answer: JSON?
    @State private var failed: String?
    @State private var offered: [String] = []
    @State private var lastAsk = ""

    var body: some View {
        if model.mediaAccount != nil {
            VStack(alignment: .leading, spacing: 0) {
                HStack(spacing: 8) {
                    Image(systemName: "film").font(.system(size: 16, weight: .semibold)).foregroundStyle(G.accent)
                    Text("Quick movie").font(.titleMedium).foregroundStyle(G.text)
                }
                if asked == nil && answer == nil && failed == nil {
                    Text("Tell me what you're in the mood for and I'll pick a film.").font(.bodySmall).foregroundStyle(G.dim)
                        .padding(.top, 4).padding(.bottom, 8)
                    ScrollView(.horizontal, showsIndicators: false) {
                        HStack(spacing: 8) {
                            ForEach(["Something funny", "A short thriller", "80s action", "Scary", "Surprise me"], id: \.self) { s in
                                Chip(text: s, small: true) { ask(s == "Surprise me" ? "" : s) }
                            }
                        }
                    }
                    .padding(.bottom, 8)
                }
                if let asked, !asked.isEmpty {
                    Text(asked).font(.bodyMedium).foregroundStyle(G.onAccent)
                        .padding(.horizontal, 12).padding(.vertical, 8)
                        .background(RoundedRectangle(cornerRadius: 16, style: .continuous).fill(G.accent))
                        .frame(maxWidth: .infinity, alignment: .trailing)
                        .padding(.vertical, 4)
                        .transition(.opacity.combined(with: .move(edge: .trailing)))
                }
                if let failed {
                    Bubble(text: failed)
                }
                if let answer {
                    QuickAnswer(answer: answer) { ask(lastAsk, again: true) }
                        .transition(.opacity)
                }
                HStack(spacing: 6) {
                    GlassField(text: $text, placeholder: "What are you in the mood for?")
                        .onSubmit(send)
                    Button(action: send) {
                        ZStack {
                            Circle().fill(G.accent)
                            if busy {
                                ProgressView().controlSize(.small).tint(G.onAccent)
                            } else {
                                Image(systemName: "paperplane.fill").font(.system(size: 16, weight: .semibold)).foregroundStyle(G.onAccent)
                            }
                        }
                        .frame(width: 44, height: 44)
                    }
                    .buttonStyle(PressStyle())
                    .hoverGlow()
                    .help("Ask")
                }
                .padding(.top, 6)
            }
            .padding(14)
            .glassCard(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
            .padding(.horizontal, 16).padding(.vertical, 10)
            .animation(.easeOut(duration: 0.25), value: answer?.o("pick").id)
            .animation(.easeOut(duration: 0.25), value: asked)
        }
    }

    private func send() {
        let t = text.trimmingCharacters(in: .whitespaces)
        text = ""
        ask(t)
    }

    private func ask(_ t: String, again: Bool = false) {
        guard !busy, let account = model.mediaAccount else { return }
        busy = true
        lastAsk = t
        failed = nil
        if !again {
            asked = t
            answer = nil
        }
        Task {
            do {
                let r = try await Core.shared.obj("media.quick", ["accountId": account, "text": t, "skip": offered])
                if !r.o("pick").id.isEmpty { offered.append(r.o("pick").id) }
                answer = r
            } catch {
                answer = nil
                failed = error.localizedDescription.isEmpty ? "I couldn't find one." : error.localizedDescription
            }
            busy = false
        }
    }
}

/// A reply in the chat.
struct Bubble: View {
    let text: String

    var body: some View {
        Text(text).font(.bodyMedium).foregroundStyle(G.text)
            .padding(.horizontal, 12).padding(.vertical, 8)
            .background(RoundedRectangle(cornerRadius: 16, style: .continuous).fill(G.surfaceHigh.opacity(0.7)))
            .padding(.vertical, 4)
            .frame(maxWidth: .infinity, alignment: .leading)
    }
}

/// The film offered: the line with it, the poster, Play and Another one, and a few others.
struct QuickAnswer: View {
    @EnvironmentObject var model: AppModel
    let answer: JSON
    let again: () -> Void

    var body: some View {
        let pick = answer.o("pick")
        VStack(alignment: .leading, spacing: 0) {
            if !answer.s("reply").isEmpty { Bubble(text: answer.s("reply")) }
            if !pick.isEmpty {
                HStack(alignment: .center, spacing: 12) {
                    PosterCard(item: pick, width: 96) { model.openItem(pick) }
                    VStack(alignment: .leading, spacing: 8) {
                        Text(pick.s("name")).font(.titleSmall).foregroundStyle(G.text).lineLimit(2)
                        WhitePill(text: "Play", icon: "play.fill") { model.watch(pick) }
                        Button(action: again) {
                            HStack(spacing: 6) {
                                Image(systemName: "arrow.clockwise").font(.system(size: 13, weight: .semibold))
                                Text("Another one").font(.labelLarge)
                            }
                            .foregroundStyle(G.accent)
                            .padding(.vertical, 6)
                        }
                        .buttonStyle(PressStyle())
                        .hoverGlow()
                    }
                }
                .padding(.top, 8)
                let others = answer.a("others")
                if !others.isEmpty {
                    Text("Or").font(.labelMedium).foregroundStyle(G.dim).padding(.top, 6)
                    ScrollView(.horizontal, showsIndicators: false) {
                        HStack(alignment: .top, spacing: 8) {
                            ForEach(Array(others.enumerated()), id: \.offset) { _, o in
                                PosterCard(item: o, width: 76) { model.openItem(o) }
                            }
                        }
                        .padding(.vertical, 4)
                    }
                    .padding(.top, 4)
                }
            }
        }
    }
}

/// What a search across every server found: films, shows, episodes, collections, people.
struct MediaSearchResults: View {
    @EnvironmentObject var model: AppModel
    let query: String
    @State private var results: JSON = [:]
    @State private var problems: [String] = []
    @State private var searching = false
    @State private var searched = ""

    var body: some View {
        PageScroll {
            LazyVStack(alignment: .leading, spacing: 0) {
                ForEach(Array(problems.enumerated()), id: \.offset) { _, p in Note(p, error: true) }
                if searching && results.isEmpty { Spinner().padding(.top, 20) }
                ItemRow(title: "Movies", items: results.a("movies")) { model.openItem($0) }
                ItemRow(title: "Shows", items: results.a("series")) { model.openItem($0) }
                ItemRow(title: "Episodes", items: results.a("episodes"), wide: true) { model.openItem($0) }
                ItemRow(title: "Collections", items: results.a("collections")) { model.openItem($0) }
                let people = results.a("people")
                if !people.isEmpty {
                    SectionHeader("People")
                    SideRow(count: people.count, cardWidth: 96, artRatio: 0.875) { i, w in
                        PersonCard(name: people[i].s("name"), role: "", image: people[i].image, size: w) { model.openItem(people[i]) }
                    }
                }
                if !searching && searched == query && empty && problems.isEmpty {
                    Text("Nothing found for “\(query)”").font(.bodyMedium).foregroundStyle(G.dim)
                        .frame(maxWidth: .infinity).padding(32)
                }
                BottomRoom()
            }
        }
        .task(id: query) {
            try? await Task.sleep(nanoseconds: 350_000_000)
            guard !Task.isCancelled else { return }
            searching = true
            do {
                let r = try await Core.shared.obj("search", ["query": query])
                guard !Task.isCancelled else { return }
                results = r.o("results")
                problems = r.a("errors").map { $0.s("message") }
            } catch {
                problems = [error.localizedDescription]
            }
            searched = query
            searching = false
        }
    }

    private var empty: Bool {
        ["movies", "series", "episodes", "collections", "people"].allSatisfy { results.a($0).isEmpty }
    }
}

// ---------------------------------------------------------------- a library

/// The sorts the library offers, in menu order, with the core's ids.
let librarySorts: [(String, String)] = [
    ("name", "Name"), ("dateAdded", "Date added"), ("premiereDate", "Release date"), ("rating", "Rating"),
    ("criticRating", "Critics' rating"), ("runtime", "Length"), ("datePlayed", "Last watched"), ("random", "Random"),
]

/// A library (or folder, or collection) as a grid of posters, a page at a time, with its filters and sort.
@MainActor
final class LibraryModel: ObservableObject {
    let accountId: String
    let parentId: String
    @Published var items: [JSON] = []
    @Published var total = -1
    @Published var loading = false
    @Published var error: String?
    @Published var sort = "name"
    @Published var descending = false
    @Published var unwatched = false
    @Published var favorites = false
    @Published var genre = ""
    @Published var genres: [String] = []
    @Published var letters: [(String, Int)] = []
    var search = ""
    private var generation = 0
    private var started = false

    init(accountId: String, parentId: String) {
        self.accountId = accountId
        self.parentId = parentId
    }

    var canLoadMore: Bool { !loading && error == nil && (total < 0 || items.count < total) }

    func start() async {
        if total < 0 && !loading && items.isEmpty { await load(reset: true) }
        guard !started else { return }
        started = true
        let r = try? await Core.shared.obj("items.genres", ["accountId": accountId, "parentId": parentId])
        genres = r?["genres"] as? [String] ?? []
        await loadLetters()
    }

    private func filters() -> JSON {
        var p: JSON = ["accountId": accountId, "parentId": parentId]
        if unwatched { p["played"] = false }
        if favorites { p["favorite"] = true }
        if !genre.isEmpty { p["genres"] = [genre] }
        return p
    }

    func load(reset: Bool, limit: Int = 100) async {
        if reset {
            generation += 1
            items = []
            total = -1
            error = nil
            loading = false
        }
        guard canLoadMore else { return }
        let asked = generation
        loading = true
        var p = filters()
        p["sortBy"] = sort
        p["descending"] = descending
        p["start"] = items.count
        p["limit"] = limit
        p["grid"] = true
        if !search.isEmpty { p["search"] = search }
        do {
            let page = try await Core.shared.obj("items.list", p)
            guard asked == generation else { return }
            items += page.a("items")
            total = page["total"] == nil ? items.count : page.i("total")
        } catch {
            if asked == generation { self.error = error.localizedDescription }
        }
        if asked == generation { loading = false }
    }

    /// Loads on (bigger pages) until item [index] is in the list.
    func loadThrough(_ index: Int) async {
        var guardCount = 0
        while items.count <= index && canLoadMore && guardCount < 40 {
            guardCount += 1
            await load(reset: false, limit: 500)
        }
    }

    /// Where each letter starts (sorted by name, no search): the letter scrubber's marks.
    func loadLetters() async {
        guard sort == "name", !descending, search.isEmpty else {
            letters = []
            return
        }
        let r = try? await Core.shared.obj("items.letters", filters())
        letters = readLetters(r?["letters"])
    }

    func changed() {
        Task {
            await load(reset: true)
            await loadLetters()
        }
    }
}

/// A library's page of its own (a folder, a collection).
struct LibraryPage: View {
    let accountId: String
    let parentId: String
    let title: String

    var body: some View {
        VStack(spacing: 0) {
            BackBar(title: title)
            LibraryContent(accountId: accountId, parentId: parentId, query: "", tabs: false)
        }
    }
}

/// A library's grid with its filters and sort: on its own page, or as a section of the Media tab.
struct LibraryContent: View {
    @EnvironmentObject var model: AppModel
    @Environment(\.pageWidth) private var pageWidth
    @Environment(\.pageActive) private var active
    @StateObject private var lib: LibraryModel
    let query: String
    var tabs = true

    init(accountId: String, parentId: String, query: String, tabs: Bool = true) {
        _lib = StateObject(wrappedValue: LibraryModel(accountId: accountId, parentId: parentId))
        self.query = query
        self.tabs = tabs
    }

    var body: some View {
        let columns = [GridItem(.adaptive(minimum: 150 * artScale(pageWidth)), spacing: 10, alignment: .top)]
        VStack(spacing: 0) {
            HStack(spacing: 8) {
                FilterChip(text: "Unwatched", on: lib.unwatched) { lib.unwatched.toggle(); lib.changed() }
                FilterChip(text: "Favourites", on: lib.favorites) { lib.favorites.toggle(); lib.changed() }
                if !lib.genres.isEmpty {
                    FilterChipLabel(text: lib.genre.isEmpty ? "Genre" : lib.genre, on: !lib.genre.isEmpty)
                        .opensMenu(fromLeft: true) { genreMenu() }
                }
                Spacer()
                SortButton().opensMenu { sortMenu() }
            }
            .padding(.horizontal, 16).padding(.bottom, 4)
            ScrollViewReader { proxy in
                PageScroll {
                    VStack(alignment: .leading, spacing: 8) {
                        if lib.total >= 0 {
                            Text(lib.total == 1 ? "1 item" : "\(grouped(lib.total)) items").font(.bodySmall).foregroundStyle(G.dim)
                        }
                        LazyVGrid(columns: columns, alignment: .leading, spacing: 14) {
                            ForEach(Array(lib.items.enumerated()), id: \.offset) { i, item in
                                Group {
                                    if item.b("isFolder") && item.s("type") == "folder" {
                                        FolderCard(item: item) { model.open(.library(item.s("accountId"), item.id, item.s("name"))) }
                                    } else {
                                        PosterCard(item: item) { model.openItem(item) }
                                    }
                                }
                                .id(i)
                                .onAppear {
                                    if i >= lib.items.count - 24 && lib.canLoadMore { Task { await lib.load(reset: false) } }
                                }
                            }
                        }
                        if lib.loading { Spinner() }
                        if let e = lib.error { Retry(text: e) { lib.changed() } }
                        if !lib.loading && lib.error == nil && lib.total == 0 { Note("Nothing matches.") }
                        BottomRoom(tabs: tabs)
                    }
                    .padding(.leading, 16).padding(.trailing, lib.letters.count > 1 ? 34 : 16).padding(.top, 8)
                }
                .overlay(alignment: .trailing) {
                    if lib.letters.count > 1 {
                        LetterScrubber(letters: lib.letters) { start in
                            Task {
                                await lib.loadThrough(start)
                                proxy.scrollTo(min(start, max(0, lib.items.count - 1)), anchor: .top)
                            }
                        }
                        .padding(.top, 4).padding(.bottom, tabs ? G.bottomRoom : 24)
                    }
                }
            }
        }
        .task { await lib.start() }
        // A library that isn't showing catches up with the search when it's chosen.
        .task(id: active ? query : lib.search) {
            guard active else { return }
            let q = query.trimmingCharacters(in: .whitespaces)
            guard q != lib.search else { return }
            if !q.isEmpty { try? await Task.sleep(nanoseconds: 350_000_000) }
            guard !Task.isCancelled else { return }
            lib.search = q
            lib.changed()
        }
        .onChange(of: model.watchVersion) { _, _ in lib.changed() }
    }

    private func sortMenu() -> [MenuEntry] {
        var e = librarySorts.map { (id, label) in
            MenuEntry(label, nil, chosen: lib.sort == id) {
                guard lib.sort != id else { return }
                lib.sort = id
                // Newest, best-rated and longest first; names A to Z.
                lib.descending = id != "name"
                lib.changed()
            }
        }
        e.append(MenuEntry(lib.descending ? "Descending" : "Ascending", lib.descending ? "arrow.down" : "arrow.up") {
            lib.descending.toggle()
            lib.changed()
        })
        return e
    }

    private func genreMenu() -> [MenuEntry] {
        var e = [MenuEntry("All genres", nil, chosen: lib.genre.isEmpty) {
            guard !lib.genre.isEmpty else { return }
            lib.genre = ""
            lib.changed()
        }]
        for g in lib.genres {
            e.append(MenuEntry(g, nil, chosen: lib.genre == g) {
                guard lib.genre != g else { return }
                lib.genre = g
                lib.changed()
            })
        }
        return e
    }
}

/// A folder in a library: its picture or a folder, and its name.
struct FolderCard: View {
    let item: JSON
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            VStack(alignment: .leading, spacing: 0) {
                Color.clear.aspectRatio(2.0 / 3.0, contentMode: .fit)
                    .overlay { RemoteImage(url: item.image, placeholder: "folder.fill") }
                    .clipShape(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
                    .hoverLift()
                Text(item.s("name")).font(.bodyMedium).foregroundStyle(G.text).lineLimit(1)
                    .frame(maxWidth: .infinity, alignment: .leading).padding(.top, 6)
            }
        }
        .buttonStyle(PressStyle(scale: 0.97))
    }
}

/// A filter's look, for one that opens a menu.
struct PillLabel: View {
    let text: String
    let on: Bool
    var menu = false

    var body: some View {
        HStack(spacing: 6) {
            if on { Image(systemName: "checkmark").font(.system(size: 11, weight: .bold)) }
            Text(text).font(.labelLarge).lineLimit(1)
            if menu { Image(systemName: "chevron.down").font(.system(size: 10, weight: .semibold)) }
        }
        .foregroundStyle(on ? G.onAccent : G.text)
        .padding(.horizontal, 14).frame(height: 32)
        .background(Capsule().fill(on ? G.accent : Color.white.opacity(0.07)))
        .overlay(GlassEdge(shape: Capsule(), strength: on ? 0.3 : 0.8))
        .clipShape(Capsule())
        .contentShape(Capsule())
        .hoverGlow()
    }
}

/// The sort: a plain icon that lights up under the pointer.
struct SortButton: View {
    @State private var hovering = false

    var body: some View {
        Image(systemName: "line.3.horizontal.decrease").font(.system(size: 17, weight: .semibold)).foregroundStyle(G.text)
            .frame(width: 40, height: 40)
            .background(Circle().fill(Color.white.opacity(hovering ? 0.08 : 0)))
            .contentShape(Circle())
            .onHover { hovering = $0 }
            .help("Sort")
            .accessibilityLabel("Sort")
    }
}

/// Opens a glass menu where it's clicked.
struct OpensMenu: ViewModifier {
    @EnvironmentObject var model: AppModel
    var fromLeft = false
    let entries: () -> [MenuEntry]

    func body(content: Content) -> some View {
        content
            .contentShape(Rectangle())
            .onTapGesture(coordinateSpace: .named("window")) { p in
                model.menu = MenuRequest(anchor: CGPoint(x: p.x, y: p.y + 10), entries: entries(), fromLeft: fromLeft)
            }
    }
}

extension View {
    func opensMenu(fromLeft: Bool = false, _ entries: @escaping () -> [MenuEntry]) -> some View {
        modifier(OpensMenu(fromLeft: fromLeft, entries: entries))
    }
}
