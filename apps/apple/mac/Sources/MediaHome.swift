import Combine
import SwiftUI

/// Media: the spotlight, Quick movie, and the rows (continue watching, next up, picks, latest in each library).
struct MediaHome: View {
    @EnvironmentObject var model: AppModel
    @State private var rows: [JSON] = []
    @State private var spotlight: [JSON] = []
    @State private var spot = 0
    @State private var loaded = false
    private let timer = Timer.publish(every: 7, on: .main, in: .common).autoconnect()

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 26) {
                if !spotlight.isEmpty { Spotlight(item: spotlight[min(spot, spotlight.count - 1)]) }
                QuickMovie()
                ForEach(Array(rows.enumerated()), id: \.offset) { _, row in
                    PosterRow(title: row.s("title"), items: row.a("items")) { model.watch($0) }
                }
                if loaded && rows.isEmpty && spotlight.isEmpty { Text("Nothing here yet.").foregroundStyle(.secondary) }
            }
            .padding(24)
        }
        .task { await load() }
        .onReceive(timer) { _ in if spotlight.count > 1 { withAnimation(.easeInOut) { spot = (spot + 1) % spotlight.count } } }
    }

    private func load() async {
        do {
            let r = try await Core.shared.obj("home.rows", ["tab": "movies_tv"])
            var list: [JSON] = []
            for row in r.a("rows") {
                if row.s("style") == "hero" { spotlight = row.a("items") } else { list.append(row) }
            }
            rows = list
        } catch { model.say(error.localizedDescription) }
        loaded = true
    }
}

/// One film or show large, with its logo, what it is, a line of what it's about, and Play.
struct Spotlight: View {
    @EnvironmentObject var model: AppModel
    let item: JSON
    var body: some View {
        ZStack(alignment: .bottomLeading) {
            Artwork(url: item.backdrop ?? item.image, radius: 22)
                .frame(height: 400).frame(maxWidth: .infinity).clipped()
            LinearGradient(colors: [.black.opacity(0.85), .clear], startPoint: .leading, endPoint: .center)
                .clipShape(RoundedRectangle(cornerRadius: 22, style: .continuous))
            VStack(alignment: .leading, spacing: 10) {
                if let logo = item.logo {
                    AsyncImage(url: logo) { $0.resizable().scaledToFit() } placeholder: { Text(item.s("name")).font(.largeTitle.bold()) }
                        .frame(maxWidth: 360, maxHeight: 90, alignment: .leading)
                } else {
                    Text(item.s("name")).font(.largeTitle.bold())
                }
                Text([item.i("year") > 0 ? String(item.i("year")) : "", item.s("officialRating"),
                      (item["genres"] as? [String] ?? []).prefix(3).joined(separator: ", ")].filter { !$0.isEmpty }.joined(separator: "  ·  "))
                    .foregroundStyle(.secondary)
                Text(item.s("overview")).lineLimit(3).frame(maxWidth: 480, alignment: .leading)
                Button { model.watch(item) } label: { Label("Play", systemImage: "play.fill").padding(.horizontal, 6) }
                    .buttonStyle(.borderedProminent).controlSize(.large)
            }
            .padding(30)
        }
        .frame(height: 400)
        .id(item.id)
        .transition(.opacity)
    }
}

/// Quick movie: say what you're in the mood for and get one film, with a line saying why. One question and its
/// answer at a time; "Another one" asks again.
struct QuickMovie: View {
    @EnvironmentObject var model: AppModel
    @State private var text = ""
    @State private var asked = ""
    @State private var answer: JSON?
    @State private var offered: [String] = []
    @State private var busy = false

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Label("Quick movie", systemImage: "film").font(.title3.bold())
            if answer == nil {
                HStack {
                    ForEach(["Something funny", "A short thriller", "80s action", "Scary", "Surprise me"], id: \.self) { s in
                        Chip(label: s) { ask(s == "Surprise me" ? "" : s) }
                    }
                }
            }
            HStack {
                TextField("What are you in the mood for?", text: $text).textFieldStyle(.roundedBorder).onSubmit { ask(text) }
                Button(busy ? "…" : "Ask") { ask(text) }.disabled(busy)
            }
            if let answer, !answer.o("pick").isEmpty {
                let pick = answer.o("pick")
                if !asked.isEmpty { Text(asked).padding(.horizontal, 12).padding(.vertical, 7).background(Color.accentColor, in: Capsule())
                    .frame(maxWidth: .infinity, alignment: .trailing) }
                HStack(alignment: .top, spacing: 16) {
                    Button { model.watch(pick) } label: { Poster(item: pick, width: 130) }.buttonStyle(.plain)
                    VStack(alignment: .leading, spacing: 10) {
                        Text(answer.s("reply")).font(.body)
                        HStack {
                            Button { model.watch(pick) } label: { Label("Play", systemImage: "play.fill") }.buttonStyle(.borderedProminent)
                            Button { ask(asked, again: true) } label: { Label("Another one", systemImage: "arrow.clockwise") }
                        }
                        let others = answer.a("others")
                        if !others.isEmpty {
                            Text("Or").font(.caption).foregroundStyle(.secondary)
                            HStack(spacing: 10) {
                                ForEach(Array(others.enumerated()), id: \.offset) { _, o in
                                    Button { model.watch(o) } label: { Poster(item: o, width: 84) }.buttonStyle(.plain)
                                }
                            }
                        }
                    }
                }
            }
        }
        .padding(18).glass(20)
    }

    private func ask(_ t: String, again: Bool = false) {
        guard !busy else { return }
        busy = true
        asked = t
        if !again { offered = [] }
        Task {
            do {
                let r = try await Core.shared.obj("media.quick", ["accountId": model.mediaAccount, "text": t, "skip": offered])
                answer = r
                if !r.o("pick").id.isEmpty { offered.append(r.o("pick").id) }
            } catch { model.say(error.localizedDescription) }
            busy = false
        }
    }
}
