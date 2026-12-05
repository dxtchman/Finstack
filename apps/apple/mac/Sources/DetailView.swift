import SwiftUI

/// An album, artist, playlist, genre, mix or made playlist: its picture and name, Play and Shuffle, then the songs.
struct DetailView: View {
    @EnvironmentObject var model: AppModel
    let detail: Detail
    @State private var songs: [JSON] = []
    @State private var albums: [JSON] = []
    @State private var title = ""
    @State private var subtitle = ""
    @State private var cover: URL?

    var body: some View {
        List {
            VStack(alignment: .leading, spacing: 16) {
                Button { model.detail = nil } label: { Label("Back", systemImage: "chevron.left") }.buttonStyle(.borderless)
                HStack(alignment: .bottom, spacing: 24) {
                    Group {
                        if let cover {
                            Artwork(url: cover, radius: 20)
                        } else {
                            LinearGradient(colors: detail.colors.isEmpty ? [Color(hex: "#AA5CC3"), Color(hex: "#00A4DC")] : detail.colors.map { Color(hex: $0) },
                                           startPoint: .topLeading, endPoint: .bottomTrailing)
                                .clipShape(RoundedRectangle(cornerRadius: 20, style: .continuous))
                        }
                    }
                    .frame(width: 200, height: 200)
                    VStack(alignment: .leading, spacing: 8) {
                        Text(title).font(.largeTitle.bold())
                        if !subtitle.isEmpty { Text(subtitle).foregroundStyle(.secondary) }
                        Text("\(songs.count) \(songs.count == 1 ? "song" : "songs")").font(.callout).foregroundStyle(.secondary)
                        HStack {
                            Button { model.play(ids: songs.map { $0.id }) } label: { Label("Play", systemImage: "play.fill") }
                                .buttonStyle(.borderedProminent).disabled(songs.isEmpty)
                            Button { model.play(ids: songs.map { $0.id }, shuffle: true) } label: { Label("Shuffle", systemImage: "shuffle") }
                                .disabled(songs.isEmpty)
                        }
                    }
                }
                if !albums.isEmpty {
                    PosterRow(title: "Albums", items: albums, square: true) { model.detail = Detail(kind: "album", id: $0.id) }
                }
            }
            .padding(.vertical, 12)
            .listRowSeparator(.hidden)
            ForEach(Array(songs.enumerated()), id: \.offset) { i, s in
                SongRow(song: s, number: detail.kind == "album" ? i + 1 : nil) { model.play(ids: songs.map { $0.id }, start: s.id) }
            }
        }
        .scrollContentBackground(.hidden)
        .task(id: detail.kind + detail.id + detail.title) { await load() }
    }

    private func load() async {
        title = detail.title
        subtitle = detail.subtitle
        let a = model.musicAccount
        do {
            var r: JSON = [:]
            switch detail.kind {
            case "album": r = try await Core.shared.obj("music.album", ["accountId": a, "id": detail.id])
            case "artist": r = try await Core.shared.obj("music.artist", ["accountId": a, "id": detail.id])
            case "playlist": r = try await Core.shared.obj("music.playlist", ["accountId": a, "id": detail.id])
            case "genre":
                r = try await Core.shared.obj("music.songs", detail.family.isEmpty ? ["accountId": a, "genre": detail.id, "limit": 500]
                                                                                 : ["accountId": a, "family": detail.family, "limit": 500])
            case "mix": r = try await Core.shared.obj("music.mix", ["accountId": a, "id": detail.id])
            case "prompt": r = try await Core.shared.obj("music.prompt.songs", ["accountId": a, "id": detail.id])
            case "sonic": r = try await Core.shared.obj("music.sonicRadio", ["accountId": a, "id": detail.id])
            default: r = ["songs": detail.songs]
            }
            if !r.o("album").isEmpty {
                let al = r.o("album")
                title = al.s("name"); subtitle = al.artistLine + (al.i("year") > 0 ? "  ·  \(al.i("year"))" : ""); cover = al.image
            }
            if !r.o("artist").isEmpty { title = r.o("artist").s("name"); cover = r.o("artist").image; albums = r.a("albums") }
            if !r.o("playlist").isEmpty { title = r.o("playlist").s("name"); cover = r.o("playlist").image }
            songs = !r.a("songs").isEmpty ? r.a("songs") : !r.a("topSongs").isEmpty ? r.a("topSongs") : r.a("items")
            if cover == nil, detail.kind != "mix", detail.kind != "prompt", detail.kind != "songs" { cover = songs.first?.image }
        } catch { model.say(error.localizedDescription) }
    }
}
