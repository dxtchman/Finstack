import SwiftUI
import UniformTypeIdentifiers

/// One of Music's sections, picked in the sidebar.
struct MusicSection: View {
    @EnvironmentObject var model: AppModel
    let page: Page
    @State private var items: [JSON] = []
    @State private var total = 0
    @State private var loading = false

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            HStack(alignment: .firstTextBaseline, spacing: 10) {
                Text(page.title).font(.largeTitle.bold())
                if total > 0 { Text("\(total) \(page.title.lowercased())").foregroundStyle(.secondary) }
            }
            .padding(.horizontal, 24).padding(.top, 18)
            content
        }
        .task { await load(more: false) }
    }

    @ViewBuilder
    private var content: some View {
        switch page {
        case .forYou: ForYou()
        case .search: MusicSearch()
        case .local: LocalMusic()
        case .radio: RadioView()
        case .genres: GenreGrid()
        case .songs:
            List {
                ForEach(Array(items.enumerated()), id: \.offset) { i, song in
                    SongRow(song: song) { model.play(ids: window(around: i), start: song.id) }
                        .onAppear { if i == items.count - 20 { Task { await load(more: true) } } }
                }
            }
            .scrollContentBackground(.hidden)
        default:
            ScrollView {
                LazyVGrid(columns: [GridItem(.adaptive(minimum: 170), spacing: 18)], spacing: 22) {
                    ForEach(Array(items.enumerated()), id: \.offset) { i, item in
                        Button {
                            model.detail = Detail(kind: page == .albums ? "album" : page == .artists ? "artist" : "playlist", id: item.id)
                        } label: { Poster(item: item, width: 170, square: true) }
                        .buttonStyle(.plain)
                        .onAppear { if i == items.count - 12 { Task { await load(more: true) } } }
                    }
                }
                .padding(24)
            }
        }
    }

    /// The songs around the one picked (the queue gets a window of the list, not all of it).
    private func window(around i: Int) -> [String] {
        Array(items[max(0, i - 50)..<min(items.count, i + 450)]).map { $0.id }
    }

    private func load(more: Bool) async {
        let method: String
        switch page {
        case .songs: method = "music.songs"
        case .albums: method = "music.albums"
        case .artists: method = "music.artists"
        case .playlists: method = "music.playlists"
        default: return
        }
        if loading || (more && items.count >= total) { return }
        loading = true
        defer { loading = false }
        do {
            let r = try await Core.shared.obj(method, ["accountId": model.musicAccount, "start": more ? items.count : 0, "limit": 200])
            items = more ? items + r.a("items") : r.a("items")
            total = r.i("total")
        } catch { model.say(error.localizedDescription) }
    }
}

/// A song in a list: cover, name, who it's by, album, length. Click to play.
struct SongRow: View {
    @EnvironmentObject var model: AppModel
    let song: JSON
    var number: Int?
    let play: () -> Void
    var body: some View {
        let current = model.song?.id == song.id
        Button(action: play) {
            HStack(spacing: 12) {
                if let number {
                    Text(current ? "♪" : "\(number)").foregroundStyle(current ? Color.accentColor : .secondary).frame(width: 28)
                } else {
                    Artwork(url: song.image, radius: 6).frame(width: 38, height: 38)
                }
                VStack(alignment: .leading, spacing: 2) {
                    Text(song.s("name")).foregroundStyle(current ? Color.accentColor : .primary).lineLimit(1)
                    Text(song.artistLine).font(.caption).foregroundStyle(.secondary).lineLimit(1)
                }
                .frame(maxWidth: .infinity, alignment: .leading)
                Text(song.s("album")).font(.callout).foregroundStyle(.secondary).lineLimit(1).frame(maxWidth: 260, alignment: .leading)
                Text(clock(song.i("runtimeMs"))).font(.caption.monospacedDigit()).foregroundStyle(.secondary).frame(width: 48, alignment: .trailing)
            }
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .contextMenu {
            Button("Play Next") { model.player("music.queue.add", ["accountId": model.musicAccount, "ids": [song.id], "next": true]) }
            Button("Add to Queue") { model.player("music.queue.add", ["accountId": model.musicAccount, "ids": [song.id]]) }
            Button("Sonic Radio") { model.detail = Detail(kind: "sonic", id: song.id, title: "\(song.s("name")) sonic radio") }
        }
    }
}

/// For You: make a playlist from a sentence, the playlists the DJ made, and the mixes.
struct ForYou: View {
    @EnvironmentObject var model: AppModel
    @State private var mixes: [JSON] = []
    @State private var prompts: [JSON] = []
    @State private var text = ""
    @State private var busy = false

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 22) {
                VStack(alignment: .leading, spacing: 10) {
                    Label("Make a playlist", systemImage: "wand.and.stars").font(.title3.bold())
                    Text("Say what you want to hear, like \"chill 90s hip hop for studying\" or \"an hour of upbeat rock, no metal\".")
                        .foregroundStyle(.secondary)
                    HStack {
                        TextField("Describe a playlist", text: $text).textFieldStyle(.roundedBorder).onSubmit(make)
                        Button(busy ? "…" : "Make", action: make).disabled(busy || text.isEmpty)
                    }
                }
                .padding(18).glass(20)
                if !prompts.isEmpty {
                    Text("Made by the DJ").font(.title3.bold())
                    ScrollView(.horizontal, showsIndicators: false) {
                        HStack(spacing: 10) {
                            ForEach(Array(prompts.enumerated()), id: \.offset) { _, p in
                                Chip(label: p.s("title")) { model.detail = Detail(kind: "prompt", id: p.id, title: p.s("title"), subtitle: p.s("summary")) }
                            }
                        }
                    }
                }
                if !mixes.isEmpty {
                    Text("Made for you").font(.title3.bold())
                    LazyVGrid(columns: [GridItem(.adaptive(minimum: 180), spacing: 16)], spacing: 16) {
                        ForEach(Array(mixes.enumerated()), id: \.offset) { _, m in
                            Button {
                                model.detail = Detail(kind: "mix", id: m.id, title: m.s("title"), subtitle: m.s("subtitle"), colors: [m.s("c1"), m.s("c2")])
                            } label: { MixTile(mix: m) }.buttonStyle(.plain)
                        }
                    }
                }
            }
            .padding(24)
        }
        .task {
            mixes = (try? await Core.shared.obj("music.forYou", ["accountId": model.musicAccount]))?.a("mixes") ?? []
            prompts = (try? await Core.shared.obj("music.prompts", ["accountId": model.musicAccount]))?.a("prompts") ?? []
        }
    }

    private func make() {
        let t = text.trimmingCharacters(in: .whitespaces)
        guard !t.isEmpty else { return }
        busy = true
        Task {
            do {
                let r = try await Core.shared.obj("music.prompt", ["accountId": model.musicAccount, "text": t])
                prompts.insert(["id": r.s("id"), "title": r.s("title"), "summary": r.s("summary")], at: 0)
                model.detail = Detail(kind: "songs", title: r.s("title"), subtitle: r.s("summary"), songs: r.a("songs"))
                text = ""
            } catch { model.say(error.localizedDescription) }
            busy = false
        }
    }
}

/// A mix as a square of its colours with its name.
struct MixTile: View {
    let mix: JSON
    var body: some View {
        ZStack(alignment: .bottomLeading) {
            LinearGradient(colors: [Color(hex: mix.s("c1").isEmpty ? "#AA5CC3" : mix.s("c1")), Color(hex: mix.s("c2").isEmpty ? "#00A4DC" : mix.s("c2"))],
                           startPoint: .topLeading, endPoint: .bottomTrailing)
            Text(mix.s("title")).font(.title3.bold()).foregroundStyle(.white).padding(14)
        }
        .aspectRatio(1, contentMode: .fit)
        .clipShape(RoundedRectangle(cornerRadius: 18, style: .continuous))
    }
}

/// Genres, as a grid of names.
struct GenreGrid: View {
    @EnvironmentObject var model: AppModel
    @State private var genres: [JSON] = []
    var body: some View {
        ScrollView {
            LazyVGrid(columns: [GridItem(.adaptive(minimum: 170), spacing: 12)], spacing: 12) {
                ForEach(Array(genres.enumerated()), id: \.offset) { _, g in
                    Button {
                        model.detail = Detail(kind: "genre", id: g.s("name"), title: g.s("name"), family: g.s("id"))
                    } label: {
                        Text(g.s("name")).font(.headline).frame(maxWidth: .infinity, minHeight: 64, alignment: .bottomLeading).padding(12)
                            .glass(14)
                    }.buttonStyle(.plain)
                }
            }
            .padding(24)
        }
        .task {
            let r = try? await Core.shared.obj("music.genres", ["accountId": model.musicAccount])
            genres = r?.a("genres") ?? r?.a("items") ?? []
        }
    }
}

/// Songs, albums and artists matching what's typed.
struct MusicSearch: View {
    @EnvironmentObject var model: AppModel
    @State private var query = ""
    @State private var found: JSON = [:]
    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            TextField("Songs, albums and artists", text: $query).textFieldStyle(.roundedBorder).padding(.horizontal, 24)
            ScrollView {
                VStack(alignment: .leading, spacing: 20) {
                    if !found.a("albums").isEmpty {
                        PosterRow(title: "Albums", items: found.a("albums"), square: true) { model.detail = Detail(kind: "album", id: $0.id) }
                    }
                    if !found.a("artists").isEmpty {
                        PosterRow(title: "Artists", items: found.a("artists"), square: true) { model.detail = Detail(kind: "artist", id: $0.id) }
                    }
                    let songs = found.a("songs")
                    ForEach(Array(songs.enumerated()), id: \.offset) { _, s in
                        SongRow(song: s) { model.play(ids: songs.map { $0.id }, start: s.id) }
                    }
                }
                .padding(.horizontal, 24)
            }
        }
        .task(id: query) {
            try? await Task.sleep(nanoseconds: 250_000_000)
            guard !query.isEmpty else { found = [:]; return }
            found = (try? await Core.shared.obj("music.search", ["accountId": model.musicAccount, "query": query, "limit": 30])) ?? [:]
        }
    }
}

/// Songs in folders picked on this Mac (only those folders are read).
struct LocalMusic: View {
    @EnvironmentObject var model: AppModel
    @State private var folders: [String] = []
    @State private var songs: [JSON] = []
    @State private var picking = false
    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("Songs from folders you pick. Finstack reads only these folders, nothing else on this Mac.").foregroundStyle(.secondary)
            HStack {
                Button("Add a Folder…") { picking = true }
                Button { play(0, shuffle: false) } label: { Label("Play", systemImage: "play.fill") }.disabled(songs.isEmpty)
                Button { play(0, shuffle: true) } label: { Label("Shuffle", systemImage: "shuffle") }.disabled(songs.isEmpty)
            }
            ForEach(folders, id: \.self) { Label($0, systemImage: "folder").font(.caption).foregroundStyle(.secondary) }
            List {
                ForEach(Array(songs.enumerated()), id: \.offset) { i, s in
                    SongRow(song: ["id": "local:\(s.s("id"))", "name": s.s("title"), "albumArtist": s.s("artist"), "album": s.s("album")], number: i + 1) {
                        play(i, shuffle: false)
                    }
                }
            }
            .scrollContentBackground(.hidden)
        }
        .padding(.horizontal, 24)
        .onAppear { folders = Core.shared.callNow("settings.get", ["key": "local.folders", "default": []]) as? [String] ?? []; scan() }
        .fileImporter(isPresented: $picking, allowedContentTypes: [.folder], allowsMultipleSelection: true) { result in
            if case .success(let urls) = result {
                for u in urls where !folders.contains(u.path) { folders.append(u.path) }
                _ = Core.shared.callNow("settings.set", ["key": "local.folders", "value": folders])
                scan()
            }
        }
    }

    private func scan() {
        let kinds: Set<String> = ["mp3", "flac", "m4a", "aac", "ogg", "opus", "wav", "alac", "aiff"]
        var out: [JSON] = []
        for folder in folders {
            guard let e = FileManager.default.enumerator(at: URL(fileURLWithPath: folder), includingPropertiesForKeys: nil) else { continue }
            for case let url as URL in e where kinds.contains(url.pathExtension.lowercased()) {
                var title = url.deletingPathExtension().lastPathComponent
                var artist = url.deletingLastPathComponent().deletingLastPathComponent().lastPathComponent
                if let r = title.range(of: " - ") { artist = String(title[..<r.lowerBound]); title = String(title[r.upperBound...]) }
                title = title.replacingOccurrences(of: "^\\d+[ .\\-_]+", with: "", options: .regularExpression)
                out.append(["id": String(out.count + 1), "title": title, "artist": artist,
                            "album": url.deletingLastPathComponent().lastPathComponent, "durationMs": 0, "path": url.path])
                if out.count >= 20000 { break }
            }
        }
        songs = out
    }

    private func play(_ start: Int, shuffle: Bool) {
        model.player("music.local.play", ["songs": songs, "start": start, "shuffle": shuffle])
    }
}

/// Internet radio: favourite stations and the directory.
struct RadioView: View {
    @EnvironmentObject var model: AppModel
    @State private var stations: [JSON] = []
    @State private var query = ""
    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            TextField("Search internet radio stations", text: $query).textFieldStyle(.roundedBorder).onSubmit {
                Task { stations = (try? await Core.shared.obj("radio.search", ["query": query, "limit": 60]))?.a("stations") ?? [] }
            }
            List {
                ForEach(Array(stations.enumerated()), id: \.offset) { _, st in
                    SongRow(song: st) { model.player("radio.play", ["station": st]) }
                }
            }
            .scrollContentBackground(.hidden)
        }
        .padding(.horizontal, 24)
        .task { stations = (try? await Core.shared.obj("radio.favorites"))?.a("stations") ?? [] }
    }
}
