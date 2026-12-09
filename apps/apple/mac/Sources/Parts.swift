import AppKit
import SwiftUI

// The pieces every screen is made of, as the phone draws them in the Glass theme (HomeScreen.kt, Cards.kt, Music.kt,
// MusicLibrary.kt).

// ---------------------------------------------------------------- reading items

extension Dictionary where Key == String, Value == Any {
    var userData: JSON { o("userData") }
    var isEpisode: Bool { s("type") == "episode" }

    /// The picture for a poster: the item's own, else its show's.
    var posterURL: URL? {
        let i = o("images")
        return URL(string: i.s("primary").isEmpty ? i.s("seriesPrimary") : i.s("primary"))
    }

    /// The picture for a wide card: an episode's still, else a landscape picture.
    var wideURL: URL? {
        let i = o("images")
        let order = isEpisode ? [i.s("primary"), i.s("thumb"), i.s("backdrop")] : [i.s("thumb"), i.s("backdrop"), i.s("primary")]
        return URL(string: order.first { !$0.isEmpty } ?? "")
    }

    /// How far through, 0 to 1.
    var progress: Double {
        let pos = userData.d("positionMs")
        let run = d("runtimeMs")
        return run > 0 && pos > 0 ? Swift.min(1, pos / run) : 0
    }

    /// "S5:E14", "S1:E2–3", "E7", or "".
    var episodeLabel: String {
        guard isEpisode, self["index"] != nil else { return "" }
        let index = i("index"), end = i("indexEnd")
        let e = end > index ? "E\(index)–\(end)" : "E\(index)"
        return self["parentIndex"] != nil ? "S\(i("parentIndex")):\(e)" : e
    }

    /// The title on a card: a show's name for its episodes.
    var cardTitle: String { isEpisode && !s("seriesName").isEmpty ? s("seriesName") : s("name") }

    /// The line under a card's title.
    var cardSubtitle: String {
        switch s("type") {
        case "episode": return [episodeLabel, s("name")].filter { !$0.isEmpty }.joined(separator: " · ")
        case "series": return yearRange
        case "season": return s("seriesName")
        default: return i("year") > 0 ? String(i("year")) : ""
        }
    }

    /// A show's years: "2008–2013", "2022–" while still running, or the single year.
    var yearRange: String {
        let year = i("year")
        guard year > 0 else { return "" }
        let end = Int(s("endDate").prefix(4)) ?? 0
        if s("status") == "Continuing" { return "\(year)–" }
        return end > year ? "\(year)–\(end)" : String(year)
    }

    /// Year, rating, length and score.
    var factsLine: String {
        var parts: [String] = []
        if s("type") == "series" {
            if !yearRange.isEmpty { parts.append(yearRange) }
        } else if i("year") > 0 {
            parts.append(String(i("year")))
        }
        if !s("officialRating").isEmpty { parts.append(s("officialRating")) }
        if s("type") == "series" {
            let n = i("childCount")
            if n > 0 { parts.append(n == 1 ? "1 season" : "\(n) seasons") }
        } else if !formatRuntime(d("runtimeMs")).isEmpty {
            parts.append(formatRuntime(d("runtimeMs")))
        }
        if d("communityRating") > 0 { parts.append(String(format: "★ %.1f", d("communityRating"))) }
        return parts.joined(separator: "  ·  ")
    }

    /// What a Play button says.
    var playLabel: String {
        let pos = userData.d("positionMs"), run = d("runtimeMs")
        return pos > 0 && run > 0 ? "Resume · \(formatRuntime(run - pos)) left" : "Play"
    }

    var isPlayable: Bool { ["movie", "episode", "video", "music_video", "track"].contains(s("type")) }
}

/// "2h 3m", "45m", or "".
func formatRuntime(_ ms: Double) -> String {
    guard ms > 0 else { return "" }
    let minutes = Int((ms + 30_000) / 60_000)
    let h = minutes / 60, m = minutes % 60
    if h > 0 && m > 0 { return "\(h)h \(m)m" }
    if h > 0 { return "\(h)h" }
    return "\(max(1, m))m"
}

/// "12 songs  ·  48m".
func songCount(_ count: Int, _ runtimeMs: Double) -> String {
    var parts = [count == 1 ? "1 song" : "\(max(0, count)) songs"]
    if !formatRuntime(runtimeMs).isEmpty { parts.append(formatRuntime(runtimeMs)) }
    return parts.joined(separator: "  ·  ")
}

func grouped(_ n: Int) -> String {
    let f = NumberFormatter()
    f.numberStyle = .decimal
    return f.string(from: NSNumber(value: n)) ?? String(n)
}

/// How much bigger art gets in a wider window (more columns too: grids are adaptive).
func artScale(_ width: CGFloat) -> CGFloat {
    min(1.35, max(1, width / 1200))
}

/// The placeholder icon for an item's kind.
func artIcon(_ type: String) -> String {
    switch type {
    case "person": return "person.fill"
    case "series", "season", "episode": return "tv"
    case "album", "track", "playlist": return "music.note"
    case "artist": return "person.fill"
    case "folder": return "folder.fill"
    default: return "film"
    }
}

// ---------------------------------------------------------------- the page's surroundings

private struct PageWidthKey: EnvironmentKey {
    static let defaultValue: CGFloat = 1200
}

private struct PageActiveKey: EnvironmentKey {
    static let defaultValue = true
}

extension EnvironmentValues {
    /// The window's width, for the art's size.
    var pageWidth: CGFloat {
        get { self[PageWidthKey.self] }
        set { self[PageWidthKey.self] = newValue }
    }

    /// False for pages and sections kept underneath the one showing.
    var pageActive: Bool {
        get { self[PageActiveKey.self] }
        set { self[PageActiveKey.self] = newValue }
    }
}

struct ScrollOffsetKey: PreferenceKey {
    static let defaultValue: CGFloat = 0
    static func reduce(value: inout CGFloat, nextValue: () -> CGFloat) {
        value = nextValue()
    }
}

/// A page's vertical scroll: scrolling down shrinks the tab bar and mini player to their compact height, scrolling
/// up brings them back.
struct PageScroll<Content: View>: View {
    @EnvironmentObject var model: AppModel
    @Environment(\.pageActive) private var active
    @ViewBuilder let content: () -> Content
    @State private var space = UUID()
    @State private var anchor: CGFloat = 0

    var body: some View {
        ScrollView(.vertical) {
            content()
                .background(GeometryReader { g in
                    Color.clear.preference(key: ScrollOffsetKey.self, value: g.frame(in: .named(space)).minY)
                })
        }
        .scrollIndicators(.automatic)
        .coordinateSpace(.named(space))
        .onPreferenceChange(ScrollOffsetKey.self) { y in
            MainActor.assumeIsolated { follow(y) }
        }
    }

    private func follow(_ y: CGFloat) {
        guard active else { return }
        if y > -12 {
            if model.barCompact { model.barCompact = false }
            anchor = y
            return
        }
        if model.barCompact {
            if y < anchor { anchor = y } else if y - anchor > 28 { model.barCompact = false; anchor = y }
        } else {
            if y > anchor { anchor = y } else if anchor - y > 28 { model.barCompact = true; anchor = y }
        }
    }
}

/// The room a page leaves at its bottom for the floating tab bar and mini player.
struct BottomRoom: View {
    @EnvironmentObject var model: AppModel
    var tabs = true

    var body: some View {
        Color.clear.frame(height: (tabs ? G.bottomRoom : 24) + (model.song != nil ? G.miniRoom : 0))
    }
}

// ---------------------------------------------------------------- headers

/// A tab's header: its title, large and bold, which opens a glass menu of the tabs; then round glass buttons on the
/// right: Stats (Music), Refresh, and the tab's Settings at the far right.
struct Header: View {
    @EnvironmentObject var model: AppModel
    let title: String
    var onDeck: (() -> Void)?
    var onStats: (() -> Void)?
    var onSettings: (() -> Void)?
    var showRefresh = true
    var refreshing = false
    var onRefresh: () -> Void = {}

    var body: some View {
        HStack(spacing: 0) {
            TitleMenuButton(title: title)
            Spacer(minLength: 8)
            if let onDeck {
                Button(action: onDeck) {
                    DjDeckIcon().fill(G.text, style: FillStyle(eoFill: true))
                        .frame(width: 22, height: 22)
                        .frame(width: 42, height: 42)
                        .glassCard(Circle())
                }
                .buttonStyle(PressStyle())
                .hoverGlow()
                .padding(.horizontal, 4)
                .help("DJ Deck")
                .accessibilityLabel("DJ Deck")
            }
            if let onStats {
                HeaderButton(icon: "chart.bar.fill", label: "Stats", action: onStats)
            }
            if showRefresh {
                if refreshing {
                    ProgressView().controlSize(.small).tint(G.accent)
                        .frame(width: 42, height: 42).padding(.horizontal, 4)
                } else {
                    HeaderButton(icon: "arrow.clockwise", label: "Refresh", action: onRefresh)
                }
            }
            if let onSettings {
                HeaderButton(icon: "gearshape.fill", label: "\(title) settings", action: onSettings)
            }
        }
        .padding(.leading, 12).padding(.trailing, 8).padding(.top, 12).padding(.bottom, 8)
    }
}

/// The title with its ⌄: a way to the other tabs.
struct TitleMenuButton: View {
    @EnvironmentObject var model: AppModel
    let title: String
    @State private var hovering = false

    var body: some View {
        HStack(alignment: .center, spacing: 2) {
            Text(title).font(.pageTitle).tracking(-0.6).foregroundStyle(G.text).lineLimit(1)
            Image(systemName: "chevron.down").font(.system(size: 15, weight: .semibold)).foregroundStyle(G.dim)
                .padding(.leading, 4).offset(y: 2)
        }
        .padding(.horizontal, 8).padding(.vertical, 2)
        .background(RoundedRectangle(cornerRadius: 12, style: .continuous).fill(Color.white.opacity(hovering ? 0.06 : 0)))
        .contentShape(RoundedRectangle(cornerRadius: 12, style: .continuous))
        .onHover { hovering = $0 }
        .onTapGesture {
            let entries = Tab.allCases.map { t in
                MenuEntry(t.title, t.icon, chosen: t == model.tab) { model.choose(t) }
            }
            // Under the title, from its left edge.
            model.menu = MenuRequest(anchor: CGPoint(x: 16, y: 64), entries: entries, fromLeft: true)
        }
        .help("Other tabs")
    }
}

/// The header of a page opened from a tab's header (its Settings, Stats): the title exactly where the tab's own is,
/// Back at the far right, exactly where the gear is.
struct SettingsHeader: View {
    let title: String
    let onBack: () -> Void

    var body: some View {
        HStack(spacing: 0) {
            Text(title).font(.pageTitle).tracking(-0.6).foregroundStyle(G.text).lineLimit(1)
                .padding(.horizontal, 8).padding(.vertical, 2)
            Spacer(minLength: 8)
            HeaderButton(icon: "arrow.left", label: "Back", action: onBack)
        }
        .padding(.leading, 12).padding(.trailing, 8).padding(.top, 12).padding(.bottom, 8)
    }
}

/// A small round of glass that gives when pressed.
struct HeaderButton: View {
    let icon: String
    let label: String
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            Image(systemName: icon).font(.system(size: 17, weight: .medium)).foregroundStyle(G.text)
                .frame(width: 42, height: 42)
                .glassCard(Circle())
        }
        .buttonStyle(PressStyle())
        .hoverGlow()
        .padding(.horizontal, 4)
        .help(label)
        .accessibilityLabel(label)
    }
}

/// A page's top bar: a round glass back button, a bold title, and whatever actions it has.
struct BackBar<Actions: View>: View {
    @EnvironmentObject var model: AppModel
    let title: String
    @ViewBuilder var actions: () -> Actions

    var body: some View {
        HStack(spacing: 10) {
            BackButton()
            Text(title).font(.titleLarge).foregroundStyle(G.text).lineLimit(1)
            Spacer(minLength: 8)
            actions()
        }
        .padding(.leading, 12).padding(.trailing, 12).padding(.top, 10).padding(.bottom, 6)
    }
}

extension BackBar where Actions == EmptyView {
    init(title: String) {
        self.title = title
        self.actions = { EmptyView() }
    }
}

struct BackButton: View {
    @EnvironmentObject var model: AppModel

    var body: some View {
        Button { model.back() } label: {
            Image(systemName: "arrow.left").font(.system(size: 16, weight: .semibold)).foregroundStyle(G.text)
                .frame(width: 40, height: 40)
                .glassCard(Circle())
        }
        .buttonStyle(PressStyle())
        .hoverGlow()
        .help("Back (Esc)")
        .accessibilityLabel("Back")
    }
}

// ---------------------------------------------------------------- search and chips

/// The glass search field: a capsule of glass, the icon on the left, a clear × when there's text. ⌘F takes it.
struct GlassSearchField: View {
    @EnvironmentObject var model: AppModel
    @Environment(\.pageActive) private var active
    @Binding var text: String
    let placeholder: String
    @FocusState private var focused: Bool

    var body: some View {
        let shape = RoundedRectangle(cornerRadius: 22, style: .continuous)
        HStack(spacing: 10) {
            Image(systemName: "magnifyingglass").font(.system(size: 15, weight: .medium)).foregroundStyle(G.dim)
            TextField("", text: $text, prompt: Text(placeholder).foregroundColor(G.dim))
                .textFieldStyle(.plain)
                .font(.bodyLarge)
                .foregroundStyle(G.text)
                .focused($focused)
                .focusEffectDisabled()
            if !text.isEmpty {
                Button { text = "" } label: {
                    Image(systemName: "xmark.circle.fill").font(.system(size: 15)).foregroundStyle(G.dim)
                }
                .buttonStyle(PressStyle())
                .help("Clear")
            }
        }
        .padding(.horizontal, 16)
        .frame(height: 50)
        .background(shape.fill(Color.white.opacity(focused ? 0.09 : 0.06)))
        .overlay(shape.strokeBorder(focused ? G.accent.opacity(0.9) : Color.white.opacity(0.14), lineWidth: focused ? 1.5 : 1))
        .animation(.easeOut(duration: 0.15), value: focused)
        .contentShape(shape)
        .onTapGesture { focused = true }
        .padding(.horizontal, 16).padding(.vertical, 4)
        .onChange(of: model.searchTick) { _, _ in
            if active { focused = true }
        }
    }
}

struct ChipItem: Identifiable {
    let id: String
    let title: String
}

/// A capsule chip: the chosen one is the brighter lens, in semibold; the others glass.
struct Chip: View {
    let text: String
    var selected = false
    var small = false
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            Text(text)
                .font(small ? .labelMedium : .labelLarge)
                .fontWeight(selected ? .semibold : nil)
                .foregroundStyle(G.text)
                .lineLimit(1)
                .padding(.horizontal, small ? 12 : 14).padding(.vertical, small ? 6 : 8)
                .background(Capsule().fill(Color.white.opacity(selected ? 0.16 : 0.07)))
                .overlay(GlassEdge(shape: Capsule(), strength: selected ? 1.2 : 0.8))
                .clipShape(Capsule())
                .contentShape(Capsule())
        }
        .buttonStyle(PressStyle())
        .hoverGlow()
        .animation(.easeOut(duration: 0.18), value: selected)
    }
}

/// A sideways row of chips.
struct ChipRow: View {
    let chips: [ChipItem]
    let selected: String
    var small = false
    let pick: (String) -> Void

    var body: some View {
        ScrollView(.horizontal, showsIndicators: false) {
            HStack(spacing: 8) {
                ForEach(chips) { c in
                    Chip(text: c.title, selected: c.id == selected, small: small) { pick(c.id) }
                }
            }
            .padding(.horizontal, 16).padding(.vertical, small ? 2 : 10)
        }
    }
}

/// A filter that's on or off, as the phone's filter chips: 8 pt corners, a fine outline when off, white with a
/// tick when on.
struct FilterChip: View {
    let text: String
    let on: Bool
    let action: () -> Void

    var body: some View {
        Button(action: action) { FilterChipLabel(text: text, on: on) }
            .buttonStyle(PressStyle())
    }
}

/// A filter chip's look (also for one that opens a menu, such as Genre).
struct FilterChipLabel: View {
    let text: String
    let on: Bool
    @State private var hovering = false

    var body: some View {
        let shape = RoundedRectangle(cornerRadius: 8, style: .continuous)
        HStack(spacing: 8) {
            if on { Image(systemName: "checkmark").font(.system(size: 13, weight: .semibold)) }
            Text(text).font(.labelLarge).lineLimit(1)
        }
        .foregroundStyle(on ? G.onAccent : G.text)
        .padding(.leading, on ? 8 : 16).padding(.trailing, 16)
        .frame(height: 32)
        .background(shape.fill(on ? G.accent : Color.white.opacity(hovering ? 0.08 : 0)))
        .overlay(shape.strokeBorder(on ? Color.clear : Color(hex: "#49454F"), lineWidth: 1))
        .contentShape(shape)
        .onHover { hovering = $0 }
        .animation(.easeOut(duration: 0.15), value: on)
    }
}

// ---------------------------------------------------------------- headings and notes

struct SectionHeader: View {
    let text: String

    init(_ text: String) {
        self.text = text
    }

    var body: some View {
        Text(text).font(.titleMedium).foregroundStyle(G.text)
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(.leading, 16).padding(.trailing, 16).padding(.top, 20).padding(.bottom, 10)
    }
}

struct Spinner: View {
    var body: some View {
        ProgressView().controlSize(.small).tint(G.accent)
            .frame(maxWidth: .infinity).padding(16)
    }
}

/// A quiet line where a list would be: empty, or what's wrong.
struct Note: View {
    let text: String
    var error = false

    init(_ text: String, error: Bool = false) {
        self.text = text
        self.error = error
    }

    var body: some View {
        Text(text).font(.bodyMedium).foregroundStyle(error ? G.error : G.dim)
            .fixedSize(horizontal: false, vertical: true)
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(20)
    }
}

/// What went wrong, with Try again.
struct Retry: View {
    let text: String
    let action: () -> Void

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text(text).font(.bodyMedium).foregroundStyle(G.error).fixedSize(horizontal: false, vertical: true)
            Button(action: action) {
                Text("Try again").font(.labelLarge).foregroundStyle(G.accent)
            }
            .buttonStyle(PressStyle())
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .padding(16)
    }
}

/// A card of glass with a title and what went wrong (servers that didn't answer, a copy that failed).
struct ProblemCard: View {
    let title: String
    let lines: [String]
    var action: (String, () -> Void)?

    var body: some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(title).font(.titleSmall).foregroundStyle(G.text)
            ForEach(Array(lines.enumerated()), id: \.offset) { _, l in
                Text(l).font(.bodySmall).foregroundStyle(G.dim).fixedSize(horizontal: false, vertical: true)
            }
            if let action {
                Button(action: action.1) { Text(action.0).font(.labelLarge).foregroundStyle(G.accent) }
                    .buttonStyle(PressStyle()).padding(.top, 4)
            }
        }
        .padding(12)
        .frame(maxWidth: .infinity, alignment: .leading)
        .glassCard(RoundedRectangle(cornerRadius: 14, style: .continuous))
        .padding(.horizontal, 16).padding(.vertical, 4)
    }
}

// ---------------------------------------------------------------- buttons

/// The white capsule: Play, Resume, Make.
struct WhitePill: View {
    let text: String
    var icon: String?
    var busy = false
    var height: CGFloat = 40
    var wide = false
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            HStack(spacing: 6) {
                if busy {
                    ProgressView().controlSize(.small).tint(G.onAccent)
                } else if let icon {
                    Image(systemName: icon).font(.system(size: 14, weight: .bold))
                }
                Text(text).font(.labelLarge).fontWeight(.semibold).lineLimit(1)
            }
            .foregroundStyle(G.onAccent)
            .padding(.horizontal, 22).frame(maxWidth: wide ? .infinity : nil).frame(height: height)
            .background(Capsule().fill(G.accent))
            .contentShape(Capsule())
        }
        .buttonStyle(PressStyle())
        .hoverGlow()
    }
}

/// A capsule of glass: Shuffle, More.
struct GlassPill: View {
    let text: String
    var icon: String?
    var height: CGFloat = 40
    var wide = false
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            HStack(spacing: 6) {
                if let icon { Image(systemName: icon).font(.system(size: 14, weight: .semibold)) }
                Text(text).font(.labelLarge).lineLimit(1)
            }
            .foregroundStyle(G.text)
            .padding(.horizontal, 18).frame(maxWidth: wide ? .infinity : nil).frame(height: height)
            .glassCard(Capsule())
        }
        .buttonStyle(PressStyle())
        .hoverGlow()
    }
}

/// A round of glass with an icon.
struct GlassCircleButton: View {
    let icon: String
    var size: CGFloat = 40
    var iconSize: CGFloat = 16
    var tint: Color = G.text
    var label = ""
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            Image(systemName: icon).font(.system(size: iconSize, weight: .semibold)).foregroundStyle(tint)
                .frame(width: size, height: size)
                .glassCard(Circle())
        }
        .buttonStyle(PressStyle())
        .hoverGlow()
        .help(label)
        .accessibilityLabel(label)
    }
}

/// Play (white capsule), Shuffle (glass capsule) and, when there's [onQueue], add to the queue.
struct PlayShuffle: View {
    let onPlay: () -> Void
    let onShuffle: () -> Void
    var onQueue: (() -> Void)?

    var body: some View {
        HStack(spacing: 10) {
            WhitePill(text: "Play", icon: "play.fill", action: onPlay)
            GlassPill(text: "Shuffle", icon: "shuffle", action: onShuffle)
            if let onQueue {
                GlassCircleButton(icon: "text.append", label: "Add to queue", action: onQueue)
            }
        }
    }
}

/// The ⋮: a glass menu where it was clicked.
struct MoreButton: View {
    @EnvironmentObject var model: AppModel
    var label = "More"
    let entries: () -> [MenuEntry]
    @State private var hovering = false

    var body: some View {
        Image(systemName: "ellipsis").font(.system(size: 15, weight: .bold)).rotationEffect(.degrees(90))
            .foregroundStyle(hovering ? G.text : G.dim)
            .frame(width: 36, height: 36)
            .background(Circle().fill(Color.white.opacity(hovering ? 0.08 : 0)))
            .contentShape(Circle())
            .onHover { hovering = $0 }
            .onTapGesture(coordinateSpace: .named("window")) { p in
                model.menu = MenuRequest(anchor: p, entries: entries())
            }
            .help(label)
            .accessibilityLabel(label)
            .accessibilityAddTraits(.isButton)
    }
}

/// The same choices as a glass menu, as the system's right-click menu.
struct EntriesMenu: View {
    let entries: [MenuEntry]

    var body: some View {
        ForEach(entries) { e in
            Button { e.action() } label: {
                if let icon = e.icon { Label(e.text, systemImage: e.chosen ? "checkmark" : icon) } else { Text(e.text) }
            }
        }
    }
}

// ---------------------------------------------------------------- films and shows

/// A thin bar showing how far through something is.
struct ProgressLine: View {
    let progress: Double

    var body: some View {
        GeometryReader { g in
            ZStack(alignment: .leading) {
                Color.black.opacity(0.45)
                G.accent.frame(width: g.size.width * min(1, max(0, progress)))
            }
        }
        .frame(height: 3)
    }
}

/// A tick for watched things, or the number of unwatched episodes of a show.
struct WatchedBadge: View {
    let item: JSON

    var body: some View {
        let ud = item.userData
        if ud.b("played") {
            Image(systemName: "checkmark").font(.system(size: 10, weight: .heavy)).foregroundStyle(G.onAccent)
                .frame(width: 22, height: 22).background(Circle().fill(G.accent))
                .accessibilityLabel("Watched")
        } else if ud.i("unplayedCount") > 0 {
            Text("\(ud.i("unplayedCount"))").font(.system(size: 11, weight: .bold)).foregroundStyle(G.onAccent)
                .padding(.horizontal, 7).padding(.vertical, 2).background(Capsule().fill(G.accent))
        }
    }
}

/// A 2:3 poster with the title underneath.
struct PosterCard: View {
    let item: JSON
    var width: CGFloat?
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            VStack(alignment: .leading, spacing: 0) {
                Color.clear
                    .aspectRatio(2.0 / 3.0, contentMode: .fit)
                    .overlay { RemoteImage(url: item.posterURL, placeholder: artIcon(item.s("type"))) }
                    .overlay(alignment: .topTrailing) { WatchedBadge(item: item).padding(6) }
                    .overlay(alignment: .bottom) {
                        if item.progress > 0 { ProgressLine(progress: item.progress) }
                    }
                    .clipShape(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
                    .hoverLift()
                Text(item.cardTitle).font(.bodyMedium).foregroundStyle(G.text).lineLimit(1)
                    .frame(maxWidth: .infinity, alignment: .leading).padding(.top, 6)
                if !item.cardSubtitle.isEmpty {
                    Text(item.cardSubtitle).font(.bodySmall).foregroundStyle(G.dim).lineLimit(1)
                        .frame(maxWidth: .infinity, alignment: .leading)
                }
            }
            .frame(width: width)
        }
        .buttonStyle(PressStyle(scale: 0.97))
        .help(item.s("name"))
    }
}

/// A 16:9 card for Continue watching and Next up: the picture, progress, show and episode.
struct WideCard: View {
    let item: JSON
    let width: CGFloat
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            VStack(alignment: .leading, spacing: 0) {
                Color.clear
                    .frame(width: width, height: width * 9 / 16)
                    .overlay { RemoteImage(url: item.wideURL, placeholder: artIcon(item.s("type"))) }
                    .overlay(alignment: .bottom) {
                        if item.progress > 0 { ProgressLine(progress: item.progress) }
                    }
                    .clipShape(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
                    .hoverLift()
                Text(item.cardTitle).font(.bodyMedium).foregroundStyle(G.text).lineLimit(1)
                    .frame(maxWidth: .infinity, alignment: .leading).padding(.top, 6)
                if !item.cardSubtitle.isEmpty {
                    Text(item.cardSubtitle).font(.bodySmall).foregroundStyle(G.dim).lineLimit(1)
                        .frame(maxWidth: .infinity, alignment: .leading)
                }
            }
            .frame(width: width)
        }
        .buttonStyle(PressStyle(scale: 0.97))
        .help(item.s("name"))
    }
}

/// A round photo with a name and a role.
struct PersonCard: View {
    let name: String
    let role: String
    let image: URL?
    var size: CGFloat = 96
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            VStack(spacing: 0) {
                RemoteImage(url: image, placeholder: "person.fill")
                    .frame(width: size * 0.875, height: size * 0.875)
                    .clipShape(Circle())
                    .hoverLift()
                Text(name).font(.bodySmall).foregroundStyle(G.text).lineLimit(2).multilineTextAlignment(.center)
                    .padding(.top, 6)
                if !role.isEmpty {
                    Text(role).font(.labelSmall).foregroundStyle(G.dim).lineLimit(1)
                }
            }
            .frame(width: size)
        }
        .buttonStyle(PressStyle(scale: 0.97))
    }
}

/// A titled row that scrolls sideways (posters, or wide cards), with arrows under the pointer to page through it.
struct ItemRow: View {
    let title: String
    let items: [JSON]
    var wide = false
    let open: (JSON) -> Void

    var body: some View {
        if !items.isEmpty {
            VStack(alignment: .leading, spacing: 0) {
                SectionHeader(title)
                SideRow(count: items.count, cardWidth: wide ? 300 : 160, artRatio: wide ? 9.0 / 16.0 : 1.5) { i, w in
                    if wide {
                        WideCard(item: items[i], width: w) { open(items[i]) }
                    } else {
                        PosterCard(item: items[i], width: w) { open(items[i]) }
                    }
                }
            }
        }
    }
}

/// A sideways row of cards [cardWidth] wide (bigger in a wider window), 12 apart, with glass arrows at its ends
/// while the pointer is over it.
struct SideRow<Card: View>: View {
    @Environment(\.pageWidth) private var pageWidth
    let count: Int
    let cardWidth: CGFloat
    /// The art's height over its width, to centre the arrows on it.
    var artRatio: CGFloat = 1
    var spacing: CGFloat = 12
    @ViewBuilder let card: (Int, CGFloat) -> Card
    @State private var first: Int?
    @State private var hovering = false

    var body: some View {
        let w = (cardWidth * artScale(pageWidth)).rounded()
        let perPage = max(1, Int((pageWidth - 32 + spacing) / (w + spacing)))
        let at = first ?? 0
        ScrollView(.horizontal, showsIndicators: false) {
            LazyHStack(alignment: .top, spacing: spacing) {
                ForEach(0..<count, id: \.self) { i in
                    card(i, w).id(i)
                }
            }
            .padding(.horizontal, 16).padding(.vertical, 8)
            .scrollTargetLayout()
        }
        .scrollPosition(id: $first)
        .overlay(alignment: .topLeading) {
            if hovering && at > 0 {
                RowArrow(icon: "chevron.left") {
                    withAnimation(.spring(response: 0.45, dampingFraction: 0.9)) { first = max(0, at - perPage) }
                }
                .padding(.leading, 6).padding(.top, 8 + w * artRatio / 2 - 18)
                .transition(.opacity)
            }
        }
        .overlay(alignment: .topTrailing) {
            if hovering && at + perPage < count {
                RowArrow(icon: "chevron.right") {
                    withAnimation(.spring(response: 0.45, dampingFraction: 0.9)) { first = min(count - 1, at + perPage) }
                }
                .padding(.trailing, 6).padding(.top, 8 + w * artRatio / 2 - 18)
                .transition(.opacity)
            }
        }
        .animation(.easeOut(duration: 0.15), value: hovering)
        .onHover { hovering = $0 }
    }
}

struct RowArrow: View {
    let icon: String
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            Image(systemName: icon).font(.system(size: 14, weight: .bold)).foregroundStyle(G.text)
                .frame(width: 36, height: 36)
                .floatingGlass(Circle(), tint: 0.4)
        }
        .buttonStyle(PressStyle())
        .hoverGlow()
    }
}

// ---------------------------------------------------------------- music

/// A cover (or an artist's photo), with a note or a person while there's none. Small covers get small corners.
struct MusicCover: View {
    let url: URL?
    var size: CGFloat?
    var round = false
    var person = false
    var corner: CGFloat?

    var body: some View {
        let radius = corner ?? ((size ?? 200) < 80 ? 6 : G.cardRadius)
        Group {
            if let size {
                art.frame(width: size, height: size)
            } else {
                Color.clear.aspectRatio(1, contentMode: .fit).overlay { art }
            }
        }
        .clipShape(round ? AnyShape(Circle()) : AnyShape(RoundedRectangle(cornerRadius: radius, style: .continuous)))
    }

    private var art: some View {
        RemoteImage(url: url, placeholder: person ? "person.fill" : "music.note")
    }
}

/// An album: its cover, name, and artist · year.
struct AlbumCard: View {
    let album: JSON
    var width: CGFloat?
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            VStack(alignment: .leading, spacing: 0) {
                MusicCover(url: album.image).hoverLift()
                Text(album.s("name")).font(.bodyMedium).foregroundStyle(G.text).lineLimit(1)
                    .frame(maxWidth: .infinity, alignment: .leading).padding(.top, 6)
                let sub = [album.s("albumArtist"), album.i("year") > 0 ? String(album.i("year")) : ""].filter { !$0.isEmpty }.joined(separator: " · ")
                if !sub.isEmpty {
                    Text(sub).font(.bodySmall).foregroundStyle(G.dim).lineLimit(1).frame(maxWidth: .infinity, alignment: .leading)
                }
            }
            .frame(width: width)
        }
        .buttonStyle(PressStyle(scale: 0.97))
        .help(album.s("name"))
    }
}

/// A row of albums under a heading (an artist's albums, the ones they're on).
struct AlbumRow: View {
    @EnvironmentObject var model: AppModel
    let title: String
    let albums: [JSON]

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            SectionHeader(title)
            SideRow(count: albums.count, cardWidth: 150) { i, w in
                AlbumCard(album: albums[i], width: w) { model.open(.album(albums[i].id)) }
            }
        }
    }
}

/// A song: its cover (or its track number on an album page), name, artist · album, length, and its menu.
struct SongRow: View {
    @EnvironmentObject var model: AppModel
    let song: JSON
    var lead: String?
    var onRemove: (() -> Void)?
    let play: () -> Void
    @State private var hovering = false

    var body: some View {
        let current = model.song?.id == song.id
        HStack(spacing: 0) {
            if let lead {
                ZStack {
                    if current {
                        Image(systemName: model.playing ? "speaker.wave.2.fill" : "speaker.fill")
                            .font(.system(size: 12, weight: .semibold)).foregroundStyle(G.accent)
                    } else if hovering {
                        Image(systemName: "play.fill").font(.system(size: 12)).foregroundStyle(G.text)
                    } else {
                        Text(lead).font(.bodyMedium).foregroundStyle(G.dim)
                    }
                }
                .frame(width: 28)
            } else {
                MusicCover(url: song.image, size: 44)
                    .overlay {
                        if hovering {
                            ZStack {
                                Color.black.opacity(0.35)
                                Image(systemName: "play.fill").font(.system(size: 14)).foregroundStyle(.white)
                            }
                            .clipShape(RoundedRectangle(cornerRadius: 6, style: .continuous))
                        }
                    }
            }
            VStack(alignment: .leading, spacing: 2) {
                Text(song.s("name")).font(.bodyLarge).fontWeight(current ? .semibold : nil).foregroundStyle(G.text).lineLimit(1)
                let sub = [song.artistLine, lead == nil ? song.s("album") : ""].filter { !$0.isEmpty }.joined(separator: " · ")
                if !sub.isEmpty {
                    Text(sub).font(.bodySmall).foregroundStyle(G.dim).lineLimit(1)
                }
            }
            .padding(.horizontal, 12)
            .frame(maxWidth: .infinity, alignment: .leading)
            if song.i("runtimeMs") > 0 {
                Text(clock(song.i("runtimeMs"))).font(.labelMedium.monospacedDigit()).foregroundStyle(G.dim)
            }
            MoreButton { model.songMenu(song, showAlbum: lead == nil, onRemove: onRemove) }
                .padding(.leading, 4)
        }
        .padding(.leading, 16).padding(.trailing, 6).padding(.vertical, 6)
        .background(RoundedRectangle(cornerRadius: 12, style: .continuous).fill(Color.white.opacity(hovering ? 0.06 : 0)).padding(.horizontal, 6))
        .contentShape(Rectangle())
        .onHover { hovering = $0 }
        .onTapGesture(perform: play)
        .contextMenu { EntriesMenu(entries: model.songMenu(song, showAlbum: lead == nil, onRemove: onRemove)) }
    }
}

// ---------------------------------------------------------------- the letter scrubber

/// # and A to Z down the whole height of a list in a thin glass capsule: click or drag to jump; a letter the list
/// doesn't have goes to the next one it does. A glass bubble shows the letter by the pointer.
struct LetterScrubber: View {
    /// Where each letter starts: (letter, row).
    let letters: [(String, Int)]
    let pick: (Int) -> Void
    @State private var active: Int?
    @State private var pointerY: CGFloat = 0
    @State private var hover: Int?

    static let all: [String] = ["#"] + (65...90).map { String(Character(UnicodeScalar(UInt8($0)))) }

    var body: some View {
        let starts = Dictionary(letters.map { ($0.0, $0.1) }, uniquingKeysWith: { a, _ in a })
        GeometryReader { g in
            let h = max(g.size.height, 1)
            ZStack(alignment: .topTrailing) {
                VStack(spacing: 0) {
                    ForEach(0..<Self.all.count, id: \.self) { i in
                        Text(Self.all[i])
                            .font(.system(size: 10, weight: i == active ? .bold : .medium))
                            .foregroundStyle(color(i, has: starts[Self.all[i]] != nil))
                            .frame(maxWidth: .infinity, maxHeight: .infinity)
                    }
                }
                .padding(.vertical, 6)
                .frame(width: 22, height: h)
                .glassCard(RoundedRectangle(cornerRadius: 11, style: .continuous))
                .scaleEffect(x: hover != nil || active != nil ? 1.1 : 1, y: 1, anchor: .trailing)
                .animation(G.hover, value: hover != nil || active != nil)
                .onContinuousHover { phase in
                    switch phase {
                    case .active(let p): hover = index(p.y, h)
                    case .ended: hover = nil
                    }
                }
                .gesture(DragGesture(minimumDistance: 0)
                    .onChanged { v in pickAt(v.location.y, h, starts) }
                    .onEnded { _ in withAnimation(.easeOut(duration: 0.2)) { active = nil } })
                .padding(.trailing, 4)
                if let a = active {
                    Text(Self.all[a]).font(.system(size: 28, weight: .semibold)).foregroundStyle(G.text)
                        .frame(width: 64, height: 64)
                        .background(Circle().fill(G.surfaceHigh.opacity(0.92)))
                        .overlay(GlassEdge(shape: Circle(), strength: 1))
                        .shadow(color: .black.opacity(0.4), radius: 10, x: 0, y: 4)
                        .padding(.trailing, 44)
                        .offset(y: max(0, min(h - 64, pointerY - 32)))
                        .transition(.scale(scale: 0.6).combined(with: .opacity))
                        .allowsHitTesting(false)
                }
            }
        }
        .frame(width: 120)
        .help("Jump to a letter")
    }

    private func color(_ i: Int, has: Bool) -> Color {
        if i == active { return G.accent }
        if i == hover { return G.text }
        return has ? G.text.opacity(0.85) : G.dim.opacity(0.35)
    }

    private func index(_ y: CGFloat, _ h: CGFloat) -> Int {
        min(Self.all.count - 1, max(0, Int((y - 6) / max(1, h - 12) * CGFloat(Self.all.count))))
    }

    private func pickAt(_ y: CGFloat, _ h: CGFloat, _ starts: [String: Int]) {
        pointerY = min(max(0, y), h)
        let i = index(y, h)
        guard i != active else { return }
        withAnimation(.spring(response: 0.25, dampingFraction: 0.8)) { active = i }
        // That letter's start, or the next letter's that the list has.
        let last = letters.last?.1 ?? 0
        let target = Self.all[i...].lazy.compactMap { starts[$0] }.first ?? last
        pick(target)
    }
}

/// The core's letters ([{letter, start}] from music.letters, or [[letter, index]] from items.letters).
func readLetters(_ any: Any?) -> [(String, Int)] {
    guard let list = any as? [Any] else { return [] }
    var out: [(String, Int)] = []
    for x in list {
        if let o = x as? JSON {
            out.append((o.s("letter"), o.i("start")))
        } else if let pair = x as? [Any], pair.count >= 2, let l = pair[0] as? String {
            out.append((l, (pair[1] as? NSNumber)?.intValue ?? 0))
        }
    }
    return out
}

// ---------------------------------------------------------------- menus, questions and notes over the window

/// The glass menu something asked for (model.menu), beside where it was clicked, kept inside the window.
struct GlassMenuHost: View {
    @EnvironmentObject var model: AppModel

    var body: some View {
        if let request = model.menu {
            GlassMenuLayer(request: request) { model.menu = nil }
                .id(request.id)
                .transition(.opacity)
        }
    }
}

struct GlassMenuLayer: View {
    let request: MenuRequest
    let close: () -> Void
    @State private var shown = false

    /// The panel's size (it's drawn at this size).
    private var size: CGSize { GlassMenuPanel.size(request.entries.count) }

    var body: some View {
        GeometryReader { g in
            ZStack(alignment: .topLeading) {
                Color.black.opacity(shown ? 0.22 : 0)
                    .contentShape(Rectangle())
                    .onTapGesture(perform: close)
                GlassMenuPanel(entries: request.entries, close: close)
                    .scaleEffect(shown ? 1 : 0.85, anchor: request.fromLeft ? .topLeading : .topTrailing)
                    .opacity(shown ? 1 : 0)
                    .offset(x: x(g.size), y: y(g.size))
            }
        }
        .onAppear { withAnimation(.spring(response: 0.32, dampingFraction: 0.68)) { shown = true } }
    }

    private func x(_ s: CGSize) -> CGFloat {
        let raw = request.fromLeft ? request.anchor.x : request.anchor.x - size.width
        return min(max(12, raw), max(12, s.width - size.width - 12))
    }

    private func y(_ s: CGSize) -> CGFloat {
        var y = request.anchor.y
        if y + size.height > s.height - 12 { y = max(12, request.anchor.y - size.height) }
        return y
    }
}

/// A menu of liquid glass: an icon, the words, a tick by the current one.
struct GlassMenuPanel: View {
    let entries: [MenuEntry]
    let close: () -> Void

    static func size(_ count: Int) -> CGSize {
        CGSize(width: 270, height: min(CGFloat(count) * 44 + 16, 470))
    }

    var body: some View {
        let size = Self.size(entries.count)
        ScrollView(.vertical, showsIndicators: false) {
            VStack(spacing: 0) {
                ForEach(entries) { e in
                    GlassMenuItem(entry: e) {
                        close()
                        e.action()
                    }
                }
            }
            .padding(.vertical, 8)
        }
        .frame(width: size.width, height: size.height)
        .floatingGlass(RoundedRectangle(cornerRadius: 26, style: .continuous), tint: 0.30)
    }
}

struct GlassMenuItem: View {
    let entry: MenuEntry
    let action: () -> Void
    @State private var hovering = false

    var body: some View {
        Button(action: action) {
            HStack(spacing: 14) {
                if let icon = entry.icon {
                    Image(systemName: icon).font(.system(size: 16)).foregroundStyle(G.text).frame(width: 22)
                }
                Text(entry.text).font(.bodyLarge).fontWeight(entry.chosen ? .semibold : nil).foregroundStyle(G.text)
                    .lineLimit(1)
                    .frame(maxWidth: .infinity, alignment: .leading)
                if entry.chosen {
                    Image(systemName: "checkmark").font(.system(size: 13, weight: .bold)).foregroundStyle(G.text)
                }
            }
            .padding(.horizontal, 18).frame(height: 44)
            .background(RoundedRectangle(cornerRadius: 14, style: .continuous).fill(Color.white.opacity(hovering ? 0.10 : 0)).padding(.horizontal, 6))
            .contentShape(Rectangle())
        }
        .buttonStyle(PressStyle(scale: 0.97))
        .onHover { hovering = $0 }
    }
}

/// A question or picker in glass over the window (model.dialog).
struct DialogHost: View {
    @EnvironmentObject var model: AppModel

    var body: some View {
        if let dialog = model.dialog {
            ZStack {
                Color.black.opacity(0.35).ignoresSafeArea()
                    .onTapGesture { model.dialog = nil }
                Group {
                    switch dialog.kind {
                    case .playlists(let ids):
                        PlaylistPicker(ids: ids)
                    case .confirm(let title, let text, let button, let action):
                        ConfirmPanel(title: title, text: text, button: button, action: action)
                    }
                }
                .frame(width: 400)
                .floatingGlass(RoundedRectangle(cornerRadius: 26, style: .continuous), tint: 0.55)
                .transition(.scale(scale: 0.9).combined(with: .opacity))
            }
            .id(dialog.id)
        }
    }
}

struct ConfirmPanel: View {
    @EnvironmentObject var model: AppModel
    let title: String
    let text: String
    let button: String
    let action: () -> Void

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            Text(title).font(.titleLarge).foregroundStyle(G.text)
            Text(text).font(.bodyMedium).foregroundStyle(G.dim).fixedSize(horizontal: false, vertical: true)
            HStack(spacing: 10) {
                Spacer()
                GlassPill(text: "Cancel") { model.dialog = nil }
                WhitePill(text: button) {
                    model.dialog = nil
                    action()
                }
                .keyboardShortcut(.defaultAction)
            }
            .padding(.top, 8)
        }
        .padding(22)
    }
}

/// Picks a playlist for some songs, or makes a new one.
struct PlaylistPicker: View {
    @EnvironmentObject var model: AppModel
    let ids: [String]
    @State private var lists: [JSON]?
    @State private var making = false
    @State private var name = ""

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text(making ? "New playlist" : "Add to playlist").font(.titleLarge).foregroundStyle(G.text)
            if making {
                GlassField(text: $name, placeholder: "Name")
                    .onSubmit(make)
                HStack(spacing: 10) {
                    Spacer()
                    GlassPill(text: "Cancel") { model.dialog = nil }
                    WhitePill(text: "Make it", action: make).disabled(name.trimmingCharacters(in: .whitespaces).isEmpty)
                }
            } else if let lists {
                ScrollView {
                    VStack(alignment: .leading, spacing: 0) {
                        PickRow(text: "New playlist", icon: "plus") { making = true }
                        ForEach(Array(lists.enumerated()), id: \.offset) { _, p in
                            PickRow(text: p.s("name"), icon: nil) { add(p.id) }
                        }
                    }
                }
                .frame(maxHeight: 360)
                HStack {
                    Spacer()
                    GlassPill(text: "Cancel") { model.dialog = nil }
                }
            } else {
                Spinner()
            }
        }
        .padding(22)
        .task {
            guard let account = model.musicAccount else { return }
            lists = (try? await Core.shared.obj("music.playlists", ["accountId": account, "limit": 500]))?.a("items") ?? []
        }
    }

    private func add(_ id: String) {
        finish("music.playlist.add", ["id": id])
    }

    private func make() {
        let n = name.trimmingCharacters(in: .whitespaces)
        guard !n.isEmpty else { return }
        finish("music.playlist.create", ["name": n])
    }

    private func finish(_ method: String, _ p: JSON) {
        guard let account = model.musicAccount else { return }
        var params = p
        params["accountId"] = account
        params["ids"] = ids
        model.dialog = nil
        Task {
            do {
                _ = try await Core.shared.obj(method, params)
                model.musicVersion += 1
            } catch { model.say(error.localizedDescription) }
        }
    }
}

struct PickRow: View {
    let text: String
    let icon: String?
    let action: () -> Void
    @State private var hovering = false

    var body: some View {
        Button(action: action) {
            HStack(spacing: 12) {
                if let icon { Image(systemName: icon).font(.system(size: 14, weight: .semibold)).frame(width: 18) }
                Text(text).font(.bodyLarge).lineLimit(1)
                Spacer()
            }
            .foregroundStyle(G.text)
            .padding(.horizontal, 12).frame(height: 40)
            .background(RoundedRectangle(cornerRadius: 12, style: .continuous).fill(Color.white.opacity(hovering ? 0.08 : 0)))
            .contentShape(Rectangle())
        }
        .buttonStyle(PressStyle(scale: 0.98))
        .onHover { hovering = $0 }
    }
}

/// A text field in glass (white 6 %, a fine border, brighter when it has the keyboard).
struct GlassField: View {
    @Binding var text: String
    let placeholder: String
    var secure = false
    @FocusState private var focused: Bool

    var body: some View {
        let shape = RoundedRectangle(cornerRadius: 22, style: .continuous)
        Group {
            if secure {
                SecureField("", text: $text, prompt: Text(placeholder).foregroundColor(G.dim))
            } else {
                TextField("", text: $text, prompt: Text(placeholder).foregroundColor(G.dim))
            }
        }
        .textFieldStyle(.plain)
        .font(.bodyLarge)
        .foregroundStyle(G.text)
        .focused($focused)
        .focusEffectDisabled()
        .padding(.horizontal, 18)
        .frame(height: 48)
        .background(shape.fill(Color.white.opacity(focused ? 0.09 : 0.06)))
        .overlay(shape.strokeBorder(focused ? G.accent.opacity(0.9) : Color.white.opacity(0.14), lineWidth: focused ? 1.5 : 1))
        .contentShape(shape)
        .onTapGesture { focused = true }
        .animation(.easeOut(duration: 0.15), value: focused)
    }
}

/// What went wrong (or a word of good news), in a capsule of glass at the top; click to close it.
struct Toast: View {
    @EnvironmentObject var model: AppModel

    var body: some View {
        if let problem = model.problem {
            HStack(spacing: 10) {
                Image(systemName: model.goodNews ? "checkmark.circle.fill" : "exclamationmark.circle.fill")
                    .foregroundStyle(model.goodNews ? G.text : G.error)
                Text(problem).font(.bodyMedium).foregroundStyle(G.text).lineLimit(3)
            }
            .padding(.horizontal, 18).padding(.vertical, 12)
            .frame(maxWidth: 560)
            .floatingGlass(Capsule(), tint: 0.5)
            .onTapGesture { withAnimation { model.problem = nil } }
            .padding(.top, 14)
            .transition(.move(edge: .top).combined(with: .opacity))
        }
    }
}
