import AppKit
import SwiftUI

// The Stats page, from the Stats button on Music's header: your listening this week, month, year or ever
// (music.stats), and at the end your taste profile, what the taste model has learned from it (music.taste), with
// ways to let back in what it leaves out. As the phone draws them, in glass.

private let statsPeriods: [ChipItem] = [
    ChipItem(id: "week", title: "Week"), ChipItem(id: "month", title: "Month"),
    ChipItem(id: "year", title: "Year"), ChipItem(id: "all", title: "All time"),
]

struct StatsPage: View {
    @EnvironmentObject var model: AppModel
    /// "taste" to open at your taste profile (For You's link), else the top.
    let focus: String
    @State private var period = "month"
    @State private var stats: JSON?
    @State private var statsError: String?
    @State private var taste: JSON?
    @State private var picks: JSON = [:]
    @State private var scrolled = false

    var body: some View {
        VStack(spacing: 0) {
            SettingsHeader(title: "Stats") { model.back() }
            ScrollViewReader { proxy in
                PageScroll {
                    VStack(alignment: .leading, spacing: 0) {
                        ChipRow(chips: statsPeriods, selected: period) { id in
                            withAnimation(.easeOut(duration: 0.18)) { period = id }
                        }
                        .padding(.horizontal, -16)
                        listening
                        TasteProfile(taste: taste, picks: picks)
                            .id("taste")
                        BottomRoom(tabs: false)
                    }
                    .frame(maxWidth: 980, alignment: .leading)
                    .padding(.horizontal, 16).padding(.top, 2)
                }
                .onChange(of: taste != nil && (stats != nil || statsError != nil)) { _, ready in
                    guard ready, focus == "taste", !scrolled else { return }
                    scrolled = true
                    Task { @MainActor in
                        try? await Task.sleep(nanoseconds: 250_000_000)
                        withAnimation(.easeOut(duration: 0.35)) { proxy.scrollTo("taste", anchor: .top) }
                    }
                }
            }
        }
        .task(id: "\(model.musicAccount ?? "")|\(period)|\(model.musicVersion)") { await loadStats() }
        .task(id: "\(model.musicAccount ?? "")|\(model.musicVersion)") { await loadTaste() }
    }

    @ViewBuilder
    private var listening: some View {
        if let stats {
            StatsBody(stats: stats, period: period)
        } else if let statsError {
            Note(statsError, error: true).padding(.horizontal, -20)
        } else {
            Spinner()
        }
    }

    private func loadStats() async {
        guard let account = model.musicAccount else {
            stats = [:]
            return
        }
        do {
            stats = try await Core.shared.obj("music.stats", ["accountId": account, "period": period])
            statsError = nil
        } catch {
            statsError = error.localizedDescription
        }
    }

    private func loadTaste() async {
        guard let account = model.musicAccount else {
            taste = [:]
            return
        }
        picks = (try? await Core.shared.obj("music.taste.picks", ["accountId": account])) ?? [:]
        taste = (try? await Core.shared.obj("music.taste", ["accountId": account])) ?? [:]
    }
}

// ---------------------------------------------------------------- your listening

/// One period's numbers: the tiles, your listening personality, the top songs, artists, albums and genres, over
/// time, when you listen, and on which devices.
struct StatsBody: View {
    @EnvironmentObject var model: AppModel
    let stats: JSON
    let period: String

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            Text(summaryLine).font(.bodyMedium).foregroundStyle(G.dim).padding(.top, 2).padding(.bottom, 12)
            HStack(spacing: 10) {
                Stat(number: stats.i("minutes"), label: "Minutes")
                Stat(number: stats.i("plays"), label: "Plays")
                Stat(number: stats.i("artists"), label: "Artists")
            }
            if stats.i("plays") == 0 && stats.i("minutes") == 0 {
                Note("Nothing here yet. Songs count once you've listened to them for a little while; play some music and come back.")
                    .padding(.horizontal, -20)
            } else {
                personality
                topSongs
                topArtists
                topAlbums
                topGenres
                overTime
                whenYouListen
                devices
            }
        }
    }

    /// "Last 30 days · 12% more than the 30 days before".
    private var summaryLine: String {
        var line = stats.s("label")
        if let change = stats["change"] as? NSNumber {
            let n = change.intValue
            let before: String
            switch period {
            case "week": before = "the 7 days before"
            case "month": before = "the 30 days before"
            default: before = "last year"
            }
            if n > 0 {
                line += " · \(n)% more than \(before)"
            } else if n < 0 {
                line += " · \(-n)% less than \(before)"
            } else {
                line += " · the same as \(before)"
            }
        }
        return line
    }

    @ViewBuilder
    private var personality: some View {
        let p = stats.o("personality")
        if !p.s("name").isEmpty {
            VStack(alignment: .leading, spacing: 4) {
                Text("Your listening personality").font(.labelMedium).foregroundStyle(G.dim)
                Text(p.s("name")).font(.titleLarge).foregroundStyle(G.text)
                if !p.s("line").isEmpty {
                    Text(p.s("line")).font(.bodyMedium).foregroundStyle(G.dim).fixedSize(horizontal: false, vertical: true)
                }
            }
            .padding(16)
            .frame(maxWidth: .infinity, alignment: .leading)
            .glassCard(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
            .padding(.top, 12)
        }
    }

    @ViewBuilder
    private var topSongs: some View {
        let songs = stats.a("topSongs")
        if !songs.isEmpty {
            StatsHeading("Top songs")
            VStack(spacing: 0) {
                ForEach(Array(songs.enumerated()), id: \.offset) { i, song in
                    RankRow(rank: i + 1, image: URL(string: song.s("image")), title: song.s("name"), subtitle: song.s("artist"),
                            detail: playsLine(song)) {
                        model.playMusic(["ids": songs.map { $0.s("id") }], startId: song.s("id"))
                    }
                }
            }
            .padding(.vertical, 6)
            .glassCard(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
        }
    }

    @ViewBuilder
    private var topArtists: some View {
        let artists = stats.a("topArtists")
        if !artists.isEmpty {
            StatsHeading("Top artists")
            SideRow(count: artists.count, cardWidth: 128) { i, w in
                ArtistFace(artist: artists[i], width: w, line: "\(i + 1). " + playsLine(artists[i]))
            }
            .padding(.horizontal, -16)
        }
    }

    @ViewBuilder
    private var topAlbums: some View {
        let albums = stats.a("topAlbums")
        if !albums.isEmpty {
            StatsHeading("Top albums")
            SideRow(count: albums.count, cardWidth: 150) { i, w in
                StatAlbumCard(album: albums[i], rank: i + 1, width: w)
            }
            .padding(.horizontal, -16)
        }
    }

    @ViewBuilder
    private var topGenres: some View {
        let genres = stats.a("topGenres")
        if !genres.isEmpty {
            let top = max(0.0001, genres.map { $0.d("share") }.max() ?? 1)
            StatsHeading("Top genres")
            VStack(spacing: 12) {
                ForEach(Array(genres.enumerated()), id: \.offset) { _, g in
                    VStack(alignment: .leading, spacing: 5) {
                        HStack {
                            Text(g.s("name")).font(.bodyMedium).foregroundStyle(G.text).lineLimit(1)
                            Spacer()
                            Text("\(Int((g.d("share") * 100).rounded()))% · \(grouped(g.i("minutes"))) min")
                                .font(.labelMedium).foregroundStyle(G.dim)
                        }
                        ShareBar(fraction: g.d("share") / top, colors: genreColors(g))
                    }
                }
            }
            .padding(16)
            .glassCard(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
        }
    }

    @ViewBuilder
    private var overTime: some View {
        let timeline = stats.a("timeline")
        if timeline.count > 1 {
            StatsHeading("Over time")
            Bars(values: timeline.map { Double($0.i("minutes")) }, labels: timeline.map { $0.s("label") }, height: 110)
                .padding(16)
                .glassCard(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
        }
    }

    @ViewBuilder
    private var whenYouListen: some View {
        let hours = numbers(stats["byHour"])
        let days = numbers(stats["byWeekday"])
        let peakHour = stats["peakHour"] == nil ? -1 : stats.i("peakHour")
        let peakDay = stats["peakWeekday"] == nil ? -1 : stats.i("peakWeekday")
        if hours.count == 24 || days.count == 7 {
            StatsHeading("When you listen")
            VStack(alignment: .leading, spacing: 10) {
                if hours.count == 24 {
                    Text("By hour").font(.labelMedium).foregroundStyle(G.dim)
                    Bars(values: hours, labels: (0..<24).map { shortHour($0) }, height: 90, highlight: peakHour)
                }
                if days.count == 7 {
                    Text("By day").font(.labelMedium).foregroundStyle(G.dim).padding(.top, 6)
                    Bars(values: days, labels: ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"], height: 70, highlight: peakDay)
                }
            }
            .padding(16)
            .glassCard(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
            facts(peakHour: peakHour)
        }
    }

    /// Peak hour, the streaks and the biggest day.
    private func facts(peakHour: Int) -> some View {
        let streak = stats.o("streak")
        let busiest = stats.o("busiestDay")
        return LazyVGrid(columns: [GridItem(.adaptive(minimum: 180), spacing: 10)], spacing: 10) {
            FactTile(label: "Peak hour", value: peakHour >= 0 ? hourName(peakHour) : "–")
            FactTile(label: "Longest streak", value: days(streak.i("longest")))
            FactTile(label: "Current streak", value: days(streak.i("current")))
            FactTile(label: "Biggest day", value: busiest.isEmpty ? "–" : (busiest.s("label").isEmpty ? busiest.s("date") : busiest.s("label")),
                     detail: busiest.isEmpty ? "" : "\(grouped(busiest.i("minutes"))) min")
        }
        .padding(.top, 10)
    }

    @ViewBuilder
    private var devices: some View {
        let list = stats.a("devices")
        if list.count > 1 {
            StatsHeading("Devices")
            VStack(spacing: 0) {
                ForEach(Array(list.enumerated()), id: \.offset) { _, d in
                    HStack {
                        Image(systemName: "laptopcomputer.and.iphone").font(.system(size: 14)).foregroundStyle(G.dim).frame(width: 24)
                        Text(d.s("name")).font(.bodyMedium).foregroundStyle(G.text).lineLimit(1)
                        Spacer()
                        Text(playsLine(d)).font(.labelMedium).foregroundStyle(G.dim)
                    }
                    .padding(.horizontal, 16).padding(.vertical, 9)
                }
            }
            .padding(.vertical, 4)
            .glassCard(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
        }
    }

    private func days(_ n: Int) -> String { n == 1 ? "1 day" : "\(n) days" }
}

/// "12 plays · 40 min".
func playsLine(_ j: JSON) -> String {
    let plays = j.i("plays")
    var line = plays == 1 ? "1 play" : "\(grouped(plays)) plays"
    if j.i("minutes") > 0 { line += " · \(grouped(j.i("minutes"))) min" }
    return line
}

/// A genre's two colours (the core's "#AARRGGBB"), or the accent.
func genreColors(_ g: JSON) -> [Color] {
    let c1 = g.s("c1"), c2 = g.s("c2")
    if c1.isEmpty { return [G.accent, G.accent] }
    return [Color(hex: c1), Color(hex: c2.isEmpty ? c1 : c2)]
}

/// A list of numbers from the core's JSON.
private func numbers(_ any: Any?) -> [Double] {
    (any as? [Any] ?? []).map { ($0 as? NSNumber)?.doubleValue ?? 0 }
}

/// "12a", "6p": the hour bars' labels.
private func shortHour(_ h: Int) -> String {
    if h == 0 { return "12a" }
    if h == 12 { return "12p" }
    return h < 12 ? "\(h)a" : "\(h - 12)p"
}

struct StatsHeading: View {
    let text: String

    init(_ text: String) {
        self.text = text
    }

    var body: some View {
        Text(text).font(.titleMedium).foregroundStyle(G.text)
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(.top, 22).padding(.bottom, 10)
    }
}

/// A ranked row: the place, a picture, the name and who it's by, how much.
struct RankRow: View {
    let rank: Int
    let image: URL?
    var person = false
    let title: String
    let subtitle: String
    let detail: String
    var action: (() -> Void)?
    @State private var hovering = false

    var body: some View {
        HStack(spacing: 12) {
            Text("\(rank)").font(.titleSmall.monospacedDigit()).foregroundStyle(G.dim).frame(width: 22, alignment: .trailing)
            MusicCover(url: image, size: 40, person: person)
            VStack(alignment: .leading, spacing: 1) {
                Text(title).font(.bodyLarge).foregroundStyle(G.text).lineLimit(1)
                if !subtitle.isEmpty {
                    Text(subtitle).font(.bodySmall).foregroundStyle(G.dim).lineLimit(1)
                }
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            Text(detail).font(.labelMedium).foregroundStyle(G.dim).lineLimit(1)
        }
        .padding(.horizontal, 12).padding(.vertical, 6)
        .background(RoundedRectangle(cornerRadius: 12, style: .continuous)
            .fill(Color.white.opacity(hovering && action != nil ? 0.06 : 0)).padding(.horizontal, 4))
        .contentShape(Rectangle())
        .onHover { hovering = $0 }
        .onTapGesture { action?() }
    }
}

/// One of the top albums: its cover, name, and who it's by with how many plays.
struct StatAlbumCard: View {
    @EnvironmentObject var model: AppModel
    let album: JSON
    let rank: Int
    var width: CGFloat?

    var body: some View {
        Button {
            if !album.s("id").isEmpty { model.open(.album(album.s("id"))) }
        } label: {
            VStack(alignment: .leading, spacing: 0) {
                MusicCover(url: URL(string: album.s("image"))).hoverLift()
                Text("\(rank). \(album.s("name"))").font(.bodyMedium).foregroundStyle(G.text).lineLimit(1)
                    .frame(maxWidth: .infinity, alignment: .leading).padding(.top, 6)
                Text([album.s("artist"), playsLine(album)].filter { !$0.isEmpty }.joined(separator: " · "))
                    .font(.bodySmall).foregroundStyle(G.dim).lineLimit(2)
                    .frame(maxWidth: .infinity, alignment: .leading)
            }
            .frame(width: width)
        }
        .buttonStyle(PressStyle(scale: 0.97))
        .help(album.s("name"))
    }
}

/// A bar for a share: a faint track with the fill in [colors].
struct ShareBar: View {
    let fraction: Double
    var colors: [Color] = [G.accent, G.accent]

    var body: some View {
        GeometryReader { g in
            ZStack(alignment: .leading) {
                Capsule().fill(Color.white.opacity(0.08))
                Capsule().fill(LinearGradient(colors: colors, startPoint: .leading, endPoint: .trailing))
                    .frame(width: max(6, g.size.width * CGFloat(min(1, max(0, fraction)))))
            }
        }
        .frame(height: 7)
    }
}

/// Upright bars with a label under some of them (about eight, however many bars); the [highlight] one full white.
struct Bars: View {
    let values: [Double]
    var labels: [String] = []
    var height: CGFloat = 100
    var highlight: Int = -1

    var body: some View {
        let top = max(1, values.max() ?? 1)
        let every = max(1, Int((Double(labels.count) / 8).rounded(.up)))
        VStack(spacing: 6) {
            HStack(alignment: .bottom, spacing: 3) {
                ForEach(Array(values.enumerated()), id: \.offset) { i, v in
                    RoundedRectangle(cornerRadius: 3, style: .continuous)
                        .fill(i == highlight ? G.accent : G.accent.opacity(0.3 + 0.5 * v / top))
                        .frame(height: max(3, height * CGFloat(v / top)))
                        .frame(maxWidth: .infinity)
                        .help(i < labels.count ? "\(labels[i]): \(grouped(Int(v))) min" : "")
                }
            }
            .frame(height: height, alignment: .bottom)
            if !labels.isEmpty {
                HStack(spacing: 3) {
                    ForEach(Array(labels.enumerated()), id: \.offset) { i, l in
                        Text(i % every == 0 ? l : " ").font(.system(size: 10)).foregroundStyle(G.dim).lineLimit(1)
                            .fixedSize()
                            .frame(maxWidth: .infinity)
                    }
                }
            }
        }
    }
}

/// A fact in a glass tile: what it is, the value, a line under it.
struct FactTile: View {
    let label: String
    let value: String
    var detail = ""

    var body: some View {
        VStack(alignment: .leading, spacing: 2) {
            Text(label).font(.labelMedium).foregroundStyle(G.dim)
            Text(value).font(.titleMedium).foregroundStyle(G.text).lineLimit(2)
            if !detail.isEmpty {
                Text(detail).font(.bodySmall).foregroundStyle(G.dim)
            }
        }
        .padding(14)
        .frame(maxWidth: .infinity, alignment: .leading)
        .glassCard(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
    }
}

// ---------------------------------------------------------------- your taste profile

/// What the taste model has learned: your picks, the genres and artists you lean toward (and lately), artists you
/// might like, your listening through the day, what counts for and against, what's left out (with Allow), and
/// where it learned it.
struct TasteProfile: View {
    @EnvironmentObject var model: AppModel
    let taste: JSON?
    let picks: JSON

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            Text("Your taste profile").font(.headlineSmall).foregroundStyle(G.text).padding(.top, 34)
            Text("What your mixes, song radio and the DJ go by, learned from what you play, like, skip and leave out.")
                .font(.bodyMedium).foregroundStyle(G.dim).fixedSize(horizontal: false, vertical: true)
                .padding(.top, 2).padding(.bottom, 12)
            if let taste {
                summary(taste)
                leanings(taste)
                lately(taste)
                suggestions(taste)
                signals(taste)
                leftOut(taste)
                learnedOn(taste)
            } else {
                Spinner()
            }
        }
    }

    // The picks and the tiles.
    @ViewBuilder
    private func summary(_ t: JSON) -> some View {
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
            Stat(number: t.a("leftOut").count + t.a("blockedArtists").count, label: "Left out")
        }
        if t.i("listens") == 0 {
            Text("Your taste profile fills in as you listen: songs you play through count for them, songs you skip against.")
                .font(.bodyMedium).foregroundStyle(G.dim).fixedSize(horizontal: false, vertical: true).padding(.top, 14)
        }
    }

    // The genres and artists you lean toward, with their share.
    @ViewBuilder
    private func leanings(_ t: JSON) -> some View {
        let genres = t.a("genres")
        if !genres.isEmpty {
            StatsHeading("Genres you lean toward")
            VStack(spacing: 12) {
                ForEach(Array(genres.enumerated()), id: \.offset) { _, g in
                    VStack(alignment: .leading, spacing: 5) {
                        HStack {
                            Text(g.s("name")).font(.bodyMedium).foregroundStyle(G.text).lineLimit(1)
                            Spacer()
                            if g["percent"] != nil {
                                Text("\(Int(g.d("percent").rounded()))%").font(.labelMedium).foregroundStyle(G.dim)
                            }
                        }
                        ShareBar(fraction: g.d("share"), colors: genreColors(g))
                    }
                }
            }
            .padding(16)
            .glassCard(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
        }
        let artists = t.a("artists")
        if !artists.isEmpty {
            StatsHeading("Artists you lean toward")
            VStack(spacing: 4) {
                ForEach(Array(artists.enumerated()), id: \.offset) { _, a in
                    LeaningRow(artist: a)
                }
            }
            .padding(.vertical, 8)
            .glassCard(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
        }
    }

    // What you've played the last couple of weeks.
    @ViewBuilder
    private func lately(_ t: JSON) -> some View {
        let lately = t.o("lately")
        let genres = lately.a("genres")
        let artists = lately.a("artists")
        if !genres.isEmpty || !artists.isEmpty {
            StatsHeading("Lately")
            VStack(alignment: .leading, spacing: 10) {
                Text("What you've played the last couple of weeks counts a little extra.").font(.bodySmall).foregroundStyle(G.dim)
                if !genres.isEmpty {
                    ScrollView(.horizontal, showsIndicators: false) {
                        HStack(spacing: 8) {
                            ForEach(Array(genres.enumerated()), id: \.offset) { _, g in
                                Text(g.s("name")).font(.labelLarge).foregroundStyle(.white).lineLimit(1)
                                    .padding(.horizontal, 14).padding(.vertical, 7)
                                    .background(Capsule().fill(LinearGradient(colors: genreColors(g), startPoint: .leading, endPoint: .trailing)))
                                    .overlay(GlassEdge(shape: Capsule(), strength: 0.6))
                            }
                        }
                    }
                }
                if !artists.isEmpty {
                    ScrollView(.horizontal, showsIndicators: false) {
                        HStack(spacing: 8) {
                            ForEach(Array(artists.enumerated()), id: \.offset) { _, a in
                                ArtistChip(artist: a)
                            }
                        }
                    }
                }
            }
            .padding(16)
            .glassCard(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
        }
    }

    // Artists you might like, and your listening through the day.
    @ViewBuilder
    private func suggestions(_ t: JSON) -> some View {
        let might = t.a("mightLike")
        if !might.isEmpty {
            StatsHeading("You might like")
            SideRow(count: might.count, cardWidth: 128) { i, w in
                ArtistFace(artist: might[i], width: w)
            }
            .padding(.horizontal, -16)
        }
        let parts = t.a("timeOfDay")
        if !parts.isEmpty {
            StatsHeading("Through the day")
            VStack(spacing: 0) {
                ForEach(Array(parts.enumerated()), id: \.offset) { _, p in
                    HStack(alignment: .top, spacing: 12) {
                        VStack(alignment: .leading, spacing: 1) {
                            Text(p.s("label")).font(.titleSmall).foregroundStyle(G.text)
                            Text(p.s("hours")).font(.bodySmall).foregroundStyle(G.dim)
                        }
                        .frame(width: 130, alignment: .leading)
                        VStack(alignment: .leading, spacing: 1) {
                            let genres = (p["genres"] as? [String] ?? []).joined(separator: ", ")
                            let artists = (p["artists"] as? [String] ?? []).joined(separator: ", ")
                            if !genres.isEmpty { Text(genres).font(.bodyMedium).foregroundStyle(G.text).lineLimit(2) }
                            if !artists.isEmpty { Text(artists).font(.bodySmall).foregroundStyle(G.dim).lineLimit(2) }
                        }
                        .frame(maxWidth: .infinity, alignment: .leading)
                    }
                    .padding(.horizontal, 16).padding(.vertical, 9)
                }
            }
            .padding(.vertical, 4)
            .glassCard(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
        }
    }

    // What counts for you and against.
    @ViewBuilder
    private func signals(_ t: JSON) -> some View {
        let pros = t.a("for")
        let cons = t.a("against")
        if !pros.isEmpty || !cons.isEmpty {
            StatsHeading("What it learns from")
            HStack(alignment: .top, spacing: 10) {
                SignalCard(title: "What counts for you", rows: pros, icon: "hand.thumbsup.fill")
                SignalCard(title: "What counts against", rows: cons, icon: "hand.thumbsdown.fill")
            }
        }
    }

    // What's left out, with a way to let it back in.
    @ViewBuilder
    private func leftOut(_ t: JSON) -> some View {
        let songs = t.a("leftOut")
        let artists = t.a("blockedArtists")
        if !songs.isEmpty || !artists.isEmpty {
            StatsHeading("Left out")
            VStack(spacing: 0) {
                ForEach(Array(songs.enumerated()), id: \.offset) { _, s in
                    LeftOutRow(name: s.s("name"), why: s.s("why") == "skipped" ? "Skipped twice lately" : "You said not to play it",
                               button: "Allow") {
                        unblock(kind: s.s("kind").isEmpty ? "song" : s.s("kind"), id: s.id)
                    }
                }
                ForEach(Array(artists.enumerated()), id: \.offset) { _, a in
                    LeftOutRow(name: a.s("name"), why: "Artist you blocked", button: "Unblock") {
                        unblock(kind: "artist", id: a.id)
                    }
                }
            }
            .padding(.vertical, 4)
            .glassCard(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
        }
    }

    // Where it learned it, and how it works.
    @ViewBuilder
    private func learnedOn(_ t: JSON) -> some View {
        let devices = t.a("devices")
        if !devices.isEmpty {
            StatsHeading("Learned on")
            VStack(spacing: 0) {
                ForEach(Array(devices.enumerated()), id: \.offset) { _, d in
                    HStack {
                        Text(d.s("name") + (d.b("here") ? " · this Mac" : "")).font(.bodyMedium).foregroundStyle(G.text).lineLimit(1)
                        Spacer()
                        Text(d.i("listens") == 1 ? "1 listen" : "\(grouped(d.i("listens"))) listens").font(.labelMedium).foregroundStyle(G.dim)
                    }
                    .padding(.horizontal, 16).padding(.vertical, 9)
                }
            }
            .padding(.vertical, 4)
            .glassCard(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
        }
        let how = t["how"] as? [String] ?? []
        if !how.isEmpty {
            StatsHeading("How it works")
            VStack(alignment: .leading, spacing: 6) {
                ForEach(Array(how.enumerated()), id: \.offset) { _, line in
                    HStack(alignment: .firstTextBaseline, spacing: 8) {
                        Text("•").font(.bodySmall).foregroundStyle(G.dim)
                        Text(line).font(.bodySmall).foregroundStyle(G.dim).fixedSize(horizontal: false, vertical: true)
                    }
                }
            }
        }
    }

    private func unblock(kind: String, id: String) {
        guard let account = model.musicAccount else { return }
        Task {
            do {
                _ = try await Core.shared.obj("music.unblock", ["accountId": account, "kind": kind, "id": id])
                // Mixes, radio and this page follow.
                model.musicVersion += 1
            } catch {
                model.say(error.localizedDescription)
            }
        }
    }
}

/// An artist you lean toward: their picture, name, share and a bar (opens the artist).
struct LeaningRow: View {
    @EnvironmentObject var model: AppModel
    let artist: JSON
    @State private var hovering = false

    var body: some View {
        HStack(spacing: 12) {
            MusicCover(url: URL(string: artist.s("image")), size: 36, round: true, person: true)
            VStack(alignment: .leading, spacing: 5) {
                HStack {
                    Text(artist.s("name")).font(.bodyMedium).foregroundStyle(G.text).lineLimit(1)
                    Spacer()
                    if artist["percent"] != nil {
                        Text("\(Int(artist.d("percent").rounded()))%").font(.labelMedium).foregroundStyle(G.dim)
                    }
                }
                ShareBar(fraction: artist.d("share"))
            }
        }
        .padding(.horizontal, 14).padding(.vertical, 5)
        .background(RoundedRectangle(cornerRadius: 12, style: .continuous)
            .fill(Color.white.opacity(hovering && !artist.id.isEmpty ? 0.06 : 0)).padding(.horizontal, 4))
        .contentShape(Rectangle())
        .onHover { hovering = $0 }
        .onTapGesture {
            if !artist.id.isEmpty { model.open(.artist(artist.id)) }
        }
    }
}

/// An artist as a small glass capsule: a round picture and the name.
struct ArtistChip: View {
    @EnvironmentObject var model: AppModel
    let artist: JSON

    var body: some View {
        Button {
            if !artist.id.isEmpty { model.open(.artist(artist.id)) }
        } label: {
            HStack(spacing: 8) {
                MusicCover(url: URL(string: artist.s("image")), size: 24, round: true, person: true)
                Text(artist.s("name")).font(.labelLarge).foregroundStyle(G.text).lineLimit(1)
            }
            .padding(.leading, 4).padding(.trailing, 14).padding(.vertical, 4)
            .glassCard(Capsule())
        }
        .buttonStyle(PressStyle())
        .hoverGlow()
    }
}

/// What counts for or against: each thing, how much it weighs, and how many there are.
struct SignalCard: View {
    let title: String
    let rows: [JSON]
    let icon: String

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(spacing: 8) {
                Image(systemName: icon).font(.system(size: 13, weight: .semibold)).foregroundStyle(G.dim)
                Text(title).font(.titleSmall).foregroundStyle(G.text)
            }
            if rows.isEmpty {
                Text("Nothing yet").font(.bodySmall).foregroundStyle(G.dim)
            }
            ForEach(Array(rows.enumerated()), id: \.offset) { _, r in
                HStack(alignment: .firstTextBaseline, spacing: 10) {
                    VStack(alignment: .leading, spacing: 1) {
                        Text(r.s("label")).font(.bodyMedium).foregroundStyle(G.text)
                        if !r.s("weight").isEmpty {
                            Text(r.s("weight")).font(.bodySmall).foregroundStyle(G.dim).fixedSize(horizontal: false, vertical: true)
                        }
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                    Text(grouped(r.i("count"))).font(.titleSmall.monospacedDigit()).foregroundStyle(G.text)
                }
            }
        }
        .padding(16)
        .frame(maxWidth: .infinity, alignment: .topLeading)
        .glassCard(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
    }
}

/// Something left out: its name, why, and the button that lets it back in.
struct LeftOutRow: View {
    let name: String
    let why: String
    let button: String
    let action: () -> Void

    var body: some View {
        HStack(spacing: 12) {
            VStack(alignment: .leading, spacing: 1) {
                Text(name).font(.bodyMedium).foregroundStyle(G.text).lineLimit(1)
                Text(why).font(.bodySmall).foregroundStyle(G.dim).lineLimit(1)
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            GlassPill(text: button, height: 32, action: action)
        }
        .padding(.horizontal, 16).padding(.vertical, 7)
    }
}
