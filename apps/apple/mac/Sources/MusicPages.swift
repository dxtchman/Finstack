import AppKit
import SwiftUI

// The pages music opens over the tabs: an album, an artist, a playlist, a genre, a mix, the queue, your taste and
// Sonic Adventure. Each has the round glass back button and a bold title; Escape goes back.

/// A page's header in the middle: the big cover, the title, a line under it, a line of facts, and the buttons.
struct MusicHeader<Art: View, Buttons: View>: View {
    let title: String
    var subtitle: String = ""
    var subtitleAction: (() -> Void)?
    var facts: String = ""
    @ViewBuilder let art: () -> Art
    @ViewBuilder let buttons: () -> Buttons

    var body: some View {
        VStack(spacing: 0) {
            art()
                .shadow(color: .black.opacity(0.35), radius: 18, x: 0, y: 8)
            Text(title).font(.titleLarge).foregroundStyle(G.text).multilineTextAlignment(.center).padding(.top, 16)
            if !subtitle.isEmpty {
                if let subtitleAction {
                    Button(action: subtitleAction) {
                        Text(subtitle).font(.titleSmall).foregroundStyle(G.accent).padding(4)
                    }
                    .buttonStyle(PressStyle(scale: 0.97))
                    .hoverGlow()
                } else {
                    Text(subtitle).font(.titleSmall).foregroundStyle(G.dim).padding(4)
                }
            }
            if !facts.isEmpty {
                Text(facts).font(.bodySmall).foregroundStyle(G.dim)
            }
            buttons().padding(.top, 14)
        }
        .frame(maxWidth: .infinity)
        .padding(16)
    }
}

/// The songs part of a page, kept to a comfortable width in a wide window.
struct SongList<Rows: View>: View {
    @ViewBuilder let rows: () -> Rows

    var body: some View {
        VStack(spacing: 0) { rows() }
            .frame(maxWidth: 1100)
            .frame(maxWidth: .infinity)
    }
}

/// A page that's loading, failed, or showing.
struct PageState<Content: View>: View {
    let error: String?
    let ready: Bool
    @ViewBuilder let content: () -> Content

    var body: some View {
        if let error {
            VStack { Note(error, error: true); Spacer() }
        } else if ready {
            content()
        } else {
            VStack { Spinner(); Spacer() }
        }
    }
}

func coverSize(_ width: CGFloat, _ base: CGFloat) -> CGFloat {
    (base * artScale(width)).rounded()
}

// ---------------------------------------------------------------- album

struct AlbumPage: View {
    @EnvironmentObject var model: AppModel
    @Environment(\.pageWidth) private var pageWidth
    let albumId: String
    @State private var album: JSON?
    @State private var songs: [JSON] = []
    @State private var error: String?

    var body: some View {
        VStack(spacing: 0) {
            BackBar(title: album?.s("name") ?? "")
            PageState(error: error, ready: album != nil) {
                PageScroll {
                    LazyVStack(spacing: 0) {
                        if let album { header(album) }
                        SongList { rows }
                        BottomRoom(tabs: false)
                    }
                }
            }
        }
        .task {
            guard album == nil, let account = model.musicAccount else { return }
            do {
                let r = try await Core.shared.obj("music.album", ["accountId": account, "id": albumId])
                album = r.o("album")
                songs = r.a("songs")
            } catch { self.error = error.localizedDescription }
        }
    }

    private func header(_ album: JSON) -> some View {
        let length = songs.reduce(0.0) { $0 + $1.d("runtimeMs") }
        let facts = [album.i("year") > 0 ? String(album.i("year")) : "", songs.count == 1 ? "1 song" : "\(songs.count) songs",
                     formatRuntime(length)].filter { !$0.isEmpty }.joined(separator: "  ·  ")
        let artistId = album.a("albumArtists").first?.id ?? ""
        return MusicHeader(title: album.s("name"), subtitle: album.s("albumArtist"),
                           subtitleAction: artistId.isEmpty ? nil : { model.open(.artist(artistId)) }, facts: facts) {
            MusicCover(url: album.image, size: coverSize(pageWidth, 220))
        } buttons: {
            PlayShuffle(onPlay: { model.playMusic(["albumId": albumId]) },
                        onShuffle: { model.playMusic(["albumId": albumId], shuffle: true) },
                        onQueue: { model.addToQueue(["albumId": albumId], next: false) })
        }
    }

    @ViewBuilder
    private var rows: some View {
        let discs = Set(songs.map { $0.i("parentIndex") })
        ForEach(Array(songs.enumerated()), id: \.offset) { i, song in
            if discs.count > 1 && (i == 0 || songs[i - 1].i("parentIndex") != song.i("parentIndex")) {
                Text("Disc \(song.i("parentIndex"))").font(.labelLarge).foregroundStyle(G.dim)
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .padding(.leading, 16).padding(.top, 16).padding(.bottom, 4)
            }
            SongRow(song: song, lead: song.i("index") > 0 ? String(song.i("index")) : "") {
                model.playMusic(["albumId": albumId], startId: song.id)
            }
        }
    }
}

// ---------------------------------------------------------------- artist

struct ArtistPage: View {
    @EnvironmentObject var model: AppModel
    let artistId: String
    @State private var artist: JSON?
    @State private var albums: [JSON] = []
    @State private var appearsOn: [JSON] = []
    @State private var topSongs: [JSON] = []
    @State private var error: String?

    var body: some View {
        VStack(spacing: 0) {
            BackBar(title: artist?.s("name") ?? "")
            PageState(error: error, ready: artist != nil) {
                PageScroll {
                    LazyVStack(spacing: 0) {
                        if let artist {
                            MusicHeader(title: artist.s("name")) {
                                MusicCover(url: artist.image, size: 160, round: true, person: true)
                            } buttons: {
                                PlayShuffle(onPlay: { model.playMusic(["artistId": artistId]) },
                                            onShuffle: { model.playMusic(["artistId": artistId], shuffle: true) })
                            }
                        }
                        if !topSongs.isEmpty {
                            SongList {
                                SectionHeader("Most played")
                                let top = Array(topSongs.prefix(10))
                                ForEach(Array(top.enumerated()), id: \.offset) { _, song in
                                    SongRow(song: song) { model.playSongs(top, start: song) }
                                }
                            }
                        }
                        if !albums.isEmpty { AlbumRow(title: "Albums", albums: albums) }
                        if !appearsOn.isEmpty { AlbumRow(title: "Appears on", albums: appearsOn) }
                        BottomRoom(tabs: false)
                    }
                }
            }
        }
        .task {
            guard artist == nil, let account = model.musicAccount else { return }
            do {
                let r = try await Core.shared.obj("music.artist", ["accountId": account, "id": artistId])
                artist = r.o("artist")
                albums = r.a("albums")
                appearsOn = r.a("appearsOn")
                topSongs = r.a("topSongs")
            } catch { self.error = error.localizedDescription }
        }
    }
}

// ---------------------------------------------------------------- playlist

struct PlaylistPage: View {
    @EnvironmentObject var model: AppModel
    @Environment(\.pageWidth) private var pageWidth
    let playlistId: String
    let title: String
    @State private var playlist: JSON?
    @State private var songs: [JSON] = []
    @State private var error: String?

    var body: some View {
        let ids = songs.map { $0.id }
        VStack(spacing: 0) {
            BackBar(title: playlist?.s("name") ?? title)
            PageState(error: error, ready: playlist != nil) {
                PageScroll {
                    LazyVStack(spacing: 0) {
                        MusicHeader(title: playlist?.s("name") ?? title,
                                    facts: songCount(songs.count, songs.reduce(0.0) { $0 + $1.d("runtimeMs") })) {
                            MusicCover(url: playlist?.image, size: coverSize(pageWidth, 200))
                        } buttons: {
                            VStack(spacing: 6) {
                                if !ids.isEmpty {
                                    PlayShuffle(onPlay: { model.playMusic(["ids": ids]) },
                                                onShuffle: { model.playMusic(["ids": ids], shuffle: true) },
                                                onQueue: { model.addToQueue(["ids": ids], next: false) })
                                }
                                Button(action: askDelete) {
                                    Text("Delete playlist").font(.labelLarge).foregroundStyle(G.dim).padding(8)
                                }
                                .buttonStyle(PressStyle(scale: 0.97))
                                .hoverGlow()
                            }
                        }
                        SongList {
                            ForEach(Array(songs.enumerated()), id: \.offset) { _, song in
                                SongRow(song: song, onRemove: { remove(song) }) {
                                    model.playMusic(["ids": ids], startId: song.id)
                                }
                            }
                        }
                        BottomRoom(tabs: false)
                    }
                }
            }
        }
        .task(id: model.musicVersion) { await load() }
    }

    private func load() async {
        guard let account = model.musicAccount else { return }
        do {
            show(try await Core.shared.obj("music.playlist", ["accountId": account, "id": playlistId]))
        } catch { self.error = error.localizedDescription }
    }

    private func show(_ r: JSON) {
        playlist = r.o("playlist")
        songs = r.a("songs")
    }

    private func remove(_ song: JSON) {
        guard let account = model.musicAccount else { return }
        Task {
            do {
                show(try await Core.shared.obj("music.playlist.remove", ["accountId": account, "id": playlistId,
                                                                         "entryIds": [song.s("playlistItemId")]]))
            } catch { model.say(error.localizedDescription) }
        }
    }

    private func askDelete() {
        let name = playlist?.s("name") ?? title
        let delete: () -> Void = {
            guard let account = model.musicAccount else { return }
            Task {
                do {
                    _ = try await Core.shared.obj("music.playlist.delete", ["accountId": account, "id": playlistId])
                    model.musicVersion += 1
                    model.back()
                } catch { model.say(error.localizedDescription) }
            }
        }
        model.dialog = Dialog(kind: .confirm(title: "Delete “\(name)”?", text: "It's deleted on the server too. The songs stay in your library.",
                                             button: "Delete", action: delete))
    }
}

// ---------------------------------------------------------------- genre

/// A genre: play or shuffle its songs, and its albums with the letter scrubber.
struct GenrePage: View {
    @EnvironmentObject var model: AppModel
    @Environment(\.pageWidth) private var pageWidth
    let family: String
    let name: String
    @StateObject private var albums = MusicListModel("music.albums")
    @State private var query = ""
    @State private var letters: [(String, Int)] = []

    var body: some View {
        let q = query.trimmingCharacters(in: .whitespaces)
        let marks = q.isEmpty ? letters : []
        let columns = [GridItem(.adaptive(minimum: 170 * artScale(pageWidth)), spacing: 12, alignment: .top)]
        VStack(spacing: 0) {
            BackBar(title: name)
            GlassSearchField(text: $query, placeholder: "Search \(name)")
            ScrollViewReader { proxy in
                PageScroll {
                    VStack(spacing: 0) {
                        MusicHeader(title: name) {
                            Image(systemName: "music.note").font(.system(size: 40, weight: .semibold)).foregroundStyle(G.onAccent)
                                .frame(width: 96, height: 96)
                                .background(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous).fill(G.accent))
                        } buttons: {
                            PlayShuffle(onPlay: { play(shuffle: false) }, onShuffle: { play(shuffle: true) })
                        }
                        LazyVGrid(columns: columns, alignment: .leading, spacing: 16) {
                            ForEach(Array(albums.items.enumerated()), id: \.offset) { i, album in
                                AlbumCard(album: album) { model.open(.album(album.id)) }
                                    .id(i)
                                    .onAppear {
                                        if i >= albums.items.count - 40 && albums.canLoadMore { Task { await albums.load() } }
                                    }
                            }
                        }
                        if albums.loading { Spinner() }
                        if let e = albums.error { Note(e, error: true) }
                        BottomRoom(tabs: false)
                    }
                    .padding(.leading, 16).padding(.trailing, marks.count > 1 ? 34 : 16)
                }
                .overlay(alignment: .trailing) {
                    if marks.count > 1 {
                        LetterScrubber(letters: marks) { start in
                            Task {
                                await albums.loadThrough(start)
                                proxy.scrollTo(min(start, max(0, albums.items.count - 1)), anchor: .top)
                            }
                        }
                        .padding(.top, 4).padding(.bottom, 24 + (model.song != nil ? G.miniRoom : 0))
                    }
                }
            }
        }
        .task(id: "\(q)|\(model.musicVersion)") {
            if !q.isEmpty { try? await Task.sleep(nanoseconds: 300_000_000) }
            guard !Task.isCancelled, let account = model.musicAccount else { return }
            await albums.show(account: account, query: q, version: model.musicVersion, sortBy: "name", extra: ["family": family])
        }
        .task(id: model.musicVersion) {
            letters = await musicLetters(model.musicAccount, "albums", family: family)
        }
    }

    /// Up to 1000 of the genre's songs, picked at random for Shuffle.
    private func play(shuffle: Bool) {
        guard let account = model.musicAccount else { return }
        Task {
            do {
                let r = try await Core.shared.obj("music.songs", ["accountId": account, "family": family,
                                                                  "sortBy": shuffle ? "random" : "album", "limit": 1000])
                let ids = r.a("items").map { $0.id }
                if !ids.isEmpty { model.playMusic(["ids": ids]) }
            } catch { model.say(error.localizedDescription) }
        }
    }
}

// ---------------------------------------------------------------- mix

/// A list of songs from the core (a mix, a song radio, an Instant mix, a playlist from a sentence), in that order.
struct MixPage: View {
    @EnvironmentObject var model: AppModel
    let mix: MixRef
    @State private var songs: [JSON]?
    @State private var error: String?

    var body: some View {
        VStack(spacing: 0) {
            BackBar(title: mix.title)
            PageState(error: error, ready: songs != nil) {
                let list = songs ?? []
                PageScroll {
                    LazyVStack(spacing: 0) {
                        VStack(spacing: 14) {
                            MixCard(mix: card(list.count), width: 180)
                                .shadow(color: .black.opacity(0.3), radius: 16, x: 0, y: 8)
                            if !list.isEmpty {
                                PlayShuffle(onPlay: { model.playSongs(list) },
                                            onShuffle: { model.playSongs(list, shuffle: true) },
                                            onQueue: { model.addToQueue(["ids": list.map { $0.id }], next: false) })
                            } else {
                                Note("Nothing in your library fits this yet.")
                            }
                        }
                        .frame(maxWidth: .infinity)
                        .padding(16)
                        SongList {
                            ForEach(Array(list.enumerated()), id: \.offset) { _, song in
                                SongRow(song: song) { model.playSongs(list, start: song) }
                            }
                        }
                        BottomRoom(tabs: false)
                    }
                }
            }
        }
        .task {
            guard songs == nil, let account = model.musicAccount else { return }
            do {
                songs = try await Core.shared.obj(mix.fetch, ["accountId": account, "id": mix.id]).a("songs")
            } catch { self.error = error.localizedDescription }
        }
    }

    private func card(_ count: Int) -> JSON {
        var j: JSON = ["id": mix.id, "title": mix.title, "subtitle": mix.subtitle, "covers": mix.covers, "count": count]
        if !mix.c1.isEmpty {
            j["c1"] = mix.c1
            j["c2"] = mix.c2
        }
        return j
    }
}

// ---------------------------------------------------------------- queue

/// What plays next, in play order (the shuffled order while shuffled). Drag the handle to move a song; × removes it.
struct QueuePage: View {
    @EnvironmentObject var model: AppModel
    @State private var order: [JSON] = []
    @State private var dragFrom = -1
    @State private var dragOffset: CGFloat = 0
    @State private var scrolled = false
    private let rowHeight: CGFloat = 64

    var body: some View {
        let current = model.queue.s("current")
        VStack(spacing: 0) {
            BackBar(title: "Queue") {
                if order.count > 1 {
                    GlassPill(text: "Clear", height: 34) { model.command("music.queue.clear") }
                }
            }
            if order.isEmpty {
                Note("Nothing is queued.")
            }
            ScrollViewReader { proxy in
                PageScroll {
                    LazyVStack(spacing: 0) {
                        ForEach(Array(order.enumerated()), id: \.offset) { i, entry in
                            QueueRow(entry: entry, playing: entry.s("entryId") == current, dragging: dragFrom == i,
                                     drag: { dy in
                                         if dragFrom < 0 { dragFrom = i }
                                         dragOffset = dy
                                     }, drop: drop)
                                .frame(height: rowHeight)
                                .offset(y: offset(i))
                                .zIndex(dragFrom == i ? 1 : 0)
                                .id(i)
                        }
                        BottomRoom(tabs: false)
                    }
                    .frame(maxWidth: 1100)
                    .frame(maxWidth: .infinity)
                }
                .onChange(of: order.count) { _, _ in
                    guard !scrolled, let at = order.firstIndex(where: { $0.s("entryId") == current }), at > 0 else { return }
                    scrolled = true
                    proxy.scrollTo(at, anchor: .center)
                }
            }
        }
        .onAppear { order = model.queue.a("entries") }
        .task {
            if let q = try? await Core.shared.obj("music.queue") { model.queue = q }
        }
        .onChange(of: signature) { _, _ in
            if dragFrom < 0 { order = model.queue.a("entries") }
        }
    }

    /// The queue as it stands: its entries in order and the one playing.
    private var signature: String {
        model.queue.a("entries").map { $0.s("entryId") }.joined(separator: ",") + "|" + model.queue.s("current")
    }

    private func target(_ from: Int) -> Int {
        min(max(0, from + Int((dragOffset / rowHeight).rounded())), max(0, order.count - 1))
    }

    private func offset(_ i: Int) -> CGFloat {
        guard dragFrom >= 0 else { return 0 }
        if i == dragFrom { return dragOffset }
        let to = target(dragFrom)
        if i > dragFrom && i <= to { return -rowHeight }
        if i >= to && i < dragFrom { return rowHeight }
        return 0
    }

    private func drop() {
        let from = dragFrom
        if from >= 0 && from < order.count {
            let to = target(from)
            if to != from {
                var list = order
                list.insert(list.remove(at: from), at: to)
                order = list
                model.command("music.queue.move", ["from": from, "to": to])
            }
        }
        withAnimation(.spring(response: 0.3, dampingFraction: 0.85)) {
            dragFrom = -1
            dragOffset = 0
        }
    }
}

struct QueueRow: View {
    @EnvironmentObject var model: AppModel
    let entry: JSON
    let playing: Bool
    let dragging: Bool
    let drag: (CGFloat) -> Void
    let drop: () -> Void
    @State private var hovering = false

    var body: some View {
        let song = entry.o("song")
        HStack(spacing: 0) {
            MusicCover(url: song.image, size: 44)
            VStack(alignment: .leading, spacing: 2) {
                Text(song.s("name")).font(.bodyLarge).fontWeight(playing ? .semibold : nil).foregroundStyle(G.text).lineLimit(1)
                Text(song.artistLine).font(.bodySmall).foregroundStyle(G.dim).lineLimit(1)
            }
            .padding(.horizontal, 12)
            .frame(maxWidth: .infinity, alignment: .leading)
            if playing {
                Image(systemName: model.playing ? "speaker.wave.2.fill" : "speaker.fill").font(.system(size: 12, weight: .semibold))
                    .foregroundStyle(G.accent).padding(.trailing, 8)
            }
            Button { model.command("music.queue.remove", ["entryId": entry.s("entryId")]) } label: {
                Image(systemName: "xmark").font(.system(size: 13, weight: .semibold)).foregroundStyle(G.dim)
                    .frame(width: 36, height: 36).contentShape(Circle())
            }
            .buttonStyle(PressStyle())
            .help("Remove")
            Image(systemName: "line.3.horizontal").font(.system(size: 15, weight: .semibold)).foregroundStyle(G.dim)
                .frame(width: 44, height: 48)
                .contentShape(Rectangle())
                .gesture(DragGesture(minimumDistance: 2, coordinateSpace: .global)
                    .onChanged { v in drag(v.translation.height) }
                    .onEnded { _ in drop() })
                .help("Drag to move")
        }
        .padding(.leading, 16).padding(.trailing, 6)
        .frame(maxHeight: .infinity)
        .background(RoundedRectangle(cornerRadius: 14, style: .continuous)
            .fill(dragging ? G.surfaceHigh : Color.white.opacity(hovering ? 0.06 : 0))
            .shadow(color: .black.opacity(dragging ? 0.35 : 0), radius: 10, x: 0, y: 4)
            .padding(.horizontal, 6))
        .contentShape(Rectangle())
        .onHover { hovering = $0 }
        .onTapGesture { model.command("music.jump", ["entryId": entry.s("entryId")]) }
    }
}

// ---------------------------------------------------------------- taste

/// What Finstack has learned of your taste: listens, the artists and genres you lean toward, what's left out.
struct TastePage: View {
    @EnvironmentObject var model: AppModel
    @State private var taste: JSON?
    @State private var picks: JSON = [:]
    @State private var blocked: [JSON] = []

    var body: some View {
        VStack(spacing: 0) {
            BackBar(title: "Your taste")
            PageState(error: nil, ready: taste != nil) {
                let t = taste ?? [:]
                PageScroll {
                    VStack(alignment: .leading, spacing: 0) {
                        if !picks.s("describe").isEmpty {
                            VStack(alignment: .leading, spacing: 2) {
                                Text("Your favorite genres and artists").font(.titleSmall).foregroundStyle(G.text)
                                Text(picks.s("describe")).font(.bodySmall).foregroundStyle(G.dim)
                            }
                            .padding(14)
                            .frame(maxWidth: .infinity, alignment: .leading)
                            .glassCard(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
                            .padding(.bottom, 12)
                        }
                        HStack(spacing: 10) {
                            Stat(number: t.i("listens"), label: "Listens")
                            Stat(number: t.i("liked"), label: "Songs liked")
                            Stat(number: blocked.count, label: "Left out")
                        }
                        ShareBars(title: "Artists you lean toward", rows: t.a("artists"))
                        ShareBars(title: "Genres", rows: t.a("genres"))
                        if !blocked.isEmpty {
                            Text("Left out").font(.titleMedium).foregroundStyle(G.text).padding(.top, 20).padding(.bottom, 10)
                            ForEach(Array(blocked.enumerated()), id: \.offset) { _, b in
                                HStack {
                                    Text((b.s("kind") == "artist" ? "Artist: " : "") + b.s("name")).font(.bodyMedium).foregroundStyle(G.text)
                                    Spacer()
                                    GlassPill(text: "Allow", height: 32) { allow(b) }
                                }
                                .padding(.vertical, 4)
                            }
                        }
                        if t.i("listens") == 0 {
                            Text("Finstack learns as you listen: songs you play through count for them, songs you skip against.")
                                .font(.bodyMedium).foregroundStyle(G.dim).padding(.top, 16)
                        }
                        BottomRoom(tabs: false)
                    }
                    .frame(maxWidth: 900, alignment: .leading)
                    .padding(.horizontal, 16).padding(.top, 8)
                }
            }
        }
        .task {
            guard let account = model.musicAccount else {
                taste = [:]
                return
            }
            picks = (try? await Core.shared.obj("music.taste.picks", ["accountId": account])) ?? [:]
            blocked = (try? await Core.shared.obj("music.blocked", ["accountId": account]))?.a("blocked") ?? []
            taste = (try? await Core.shared.obj("music.taste", ["accountId": account])) ?? [:]
        }
    }

    private func allow(_ b: JSON) {
        guard let account = model.musicAccount else { return }
        Task {
            do {
                blocked = try await Core.shared.obj("music.unblock", ["accountId": account, "kind": b.s("kind"), "id": b.id]).a("blocked")
                model.musicVersion += 1
            } catch { model.say(error.localizedDescription) }
        }
    }
}

struct Stat: View {
    let number: Int
    let label: String

    var body: some View {
        VStack(alignment: .leading, spacing: 2) {
            Text(grouped(number)).font(.headlineSmall).foregroundStyle(G.accent)
            Text(label).font(.bodySmall).foregroundStyle(G.dim)
        }
        .padding(12)
        .frame(maxWidth: .infinity, alignment: .leading)
        .glassCard(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
    }
}

/// Names with a bar each for their share of the top one.
struct ShareBars: View {
    let title: String
    let rows: [JSON]

    var body: some View {
        if !rows.isEmpty {
            VStack(alignment: .leading, spacing: 8) {
                Text(title).font(.titleMedium).foregroundStyle(G.text).padding(.top, 20).padding(.bottom, 2)
                ForEach(Array(rows.enumerated()), id: \.offset) { _, r in
                    VStack(alignment: .leading, spacing: 4) {
                        Text(r.s("name").prefix(1).uppercased() + r.s("name").dropFirst()).font(.bodyMedium).foregroundStyle(G.text)
                        GeometryReader { g in
                            Capsule().fill(G.accent).frame(width: g.size.width * min(1, max(0.04, r.d("share"))))
                        }
                        .frame(height: 6)
                    }
                }
            }
        }
    }
}

// ---------------------------------------------------------------- Sonic Adventure

/// Sonic Adventure: pick two songs; the music travels from one to the other, a little at a time.
struct AdventurePage: View {
    @EnvironmentObject var model: AppModel
    @State private var from: JSON?
    @State private var to: JSON?
    @State private var picking = "from"
    @State private var query = ""
    @State private var results: [JSON] = []
    @State private var busy = false
    @State private var problem = ""

    var body: some View {
        VStack(spacing: 0) {
            BackBar(title: "Sonic Adventure")
            VStack(alignment: .leading, spacing: 6) {
                AdventureEnd(label: "From", song: from, active: picking == "from") { picking = "from"; query = "" }
                AdventureEnd(label: "To", song: to, active: picking == "to") { picking = "to"; query = "" }
                GlassField(text: $query, placeholder: picking == "from" ? "Search for the first song" : "Search for where to end up")
                    .padding(.vertical, 6)
                if !problem.isEmpty { Text(problem).font(.bodySmall).foregroundStyle(G.error) }
                WhitePill(text: busy ? "Finding the way…" : "Start the adventure", icon: "safari", busy: busy, height: 44, action: go)
                    .disabled(from == nil || to == nil || busy)
                    .opacity(from == nil || to == nil ? 0.5 : 1)
            }
            .frame(maxWidth: 760)
            .padding(.horizontal, 16)
            PageScroll {
                LazyVStack(spacing: 0) {
                    ForEach(Array(results.enumerated()), id: \.offset) { _, song in
                        PickSongRow(song: song) {
                            if picking == "from" {
                                from = song
                                picking = "to"
                            } else {
                                to = song
                            }
                            query = ""
                        }
                    }
                    BottomRoom(tabs: false)
                }
                .frame(maxWidth: 760)
                .frame(maxWidth: .infinity)
            }
        }
        .onAppear {
            if from == nil, let s = model.song, !s.id.hasPrefix("radio:"), !s.id.hasPrefix("local:") {
                from = s
                picking = "to"
            }
        }
        .task(id: query) {
            let q = query.trimmingCharacters(in: .whitespaces)
            guard !q.isEmpty, let account = model.musicAccount else {
                results = []
                return
            }
            try? await Task.sleep(nanoseconds: 250_000_000)
            guard !Task.isCancelled else { return }
            results = (try? await Core.shared.obj("music.search", ["accountId": account, "query": q, "limit": 30]))?.a("songs") ?? []
        }
    }

    private func go() {
        guard let a = from, let b = to, let account = model.musicAccount else { return }
        busy = true
        problem = ""
        Task {
            do {
                let songs = try await Core.shared.obj("music.adventure", ["accountId": account, "from": a.id, "to": b.id]).a("songs")
                model.playSongs(songs)
                model.back()
            } catch {
                problem = error.localizedDescription
            }
            busy = false
        }
    }
}

struct AdventureEnd: View {
    let label: String
    let song: JSON?
    let active: Bool
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            HStack(spacing: 10) {
                Text(label).font(.labelLarge).foregroundStyle(G.accent).frame(width: 44, alignment: .leading)
                if let song {
                    MusicCover(url: song.image, size: 40)
                    VStack(alignment: .leading, spacing: 1) {
                        Text(song.s("name")).font(.bodyMedium).foregroundStyle(G.text).lineLimit(1)
                        Text(song.artistLine).font(.bodySmall).foregroundStyle(G.dim).lineLimit(1)
                    }
                } else {
                    Text("Pick a song").font(.bodyMedium).foregroundStyle(G.dim)
                }
                Spacer()
            }
            .padding(12)
            .background(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous).fill(G.accent.opacity(active ? 0.10 : 0)))
            .glassCard(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
        }
        .buttonStyle(PressStyle(scale: 0.98))
        .hoverGlow()
    }
}

struct PickSongRow: View {
    let song: JSON
    let action: () -> Void
    @State private var hovering = false

    var body: some View {
        HStack(spacing: 12) {
            MusicCover(url: song.image, size: 44)
            VStack(alignment: .leading, spacing: 2) {
                Text(song.s("name")).font(.bodyMedium).foregroundStyle(G.text).lineLimit(1)
                Text(song.artistLine).font(.bodySmall).foregroundStyle(G.dim).lineLimit(1)
            }
            Spacer()
        }
        .padding(.horizontal, 16).padding(.vertical, 8)
        .background(RoundedRectangle(cornerRadius: 12, style: .continuous).fill(Color.white.opacity(hovering ? 0.06 : 0)).padding(.horizontal, 6))
        .contentShape(Rectangle())
        .onHover { hovering = $0 }
        .onTapGesture(perform: action)
    }
}
