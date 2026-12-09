import AppKit
import SwiftUI

/// The window: the backdrop under everything; server setup first when there's no server yet; then the tabs, with
/// pages opened over them, and the mini player and tab bar floating at the bottom.
struct ContentView: View {
    @EnvironmentObject var model: AppModel

    var body: some View {
        GeometryReader { g in
            ZStack(alignment: .top) {
                GlassBackdrop(choice: model.backdrop, cover: model.song?.image)
                Group {
                    if !model.started {
                        ProgressView().controlSize(.large).tint(G.accent)
                            .frame(maxWidth: .infinity, maxHeight: .infinity)
                    } else if model.accounts.isEmpty || model.addingServer {
                        ServerSetup()
                            .transition(.opacity)
                    } else if !model.welcomeDone {
                        Welcome()
                            .transition(.opacity)
                    } else {
                        MainView()
                            .transition(.opacity)
                    }
                }
                .animation(.easeOut(duration: 0.3), value: model.started)
                .animation(.easeOut(duration: 0.3), value: model.accounts.isEmpty)
                // Clear of the window's buttons at the top left, whether or not the title bar counts as safe area.
                .padding(.top, max(0, 26 - g.safeAreaInsets.top))
                UpdateBanner()
                Toast()
            }
            .environment(\.pageWidth, g.size.width)
            .foregroundStyle(G.text)
        }
        .frame(minWidth: 960, minHeight: 620)
    }
}

/// The tabs, the pages over them (each kept, so going back finds it as it was), and what floats.
struct MainView: View {
    @EnvironmentObject var model: AppModel

    var body: some View {
        let top = model.pages.last
        ZStack(alignment: .bottom) {
            TabsView()
                .opacity(top == nil ? 1 : 0)
                .allowsHitTesting(top == nil)
                .environment(\.pageActive, top == nil)
            ForEach(model.pages) { entry in
                let showing = entry.id == top?.id
                PageView(entry: entry)
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                    .opacity(showing ? 1 : 0)
                    .allowsHitTesting(showing)
                    .accessibilityHidden(!showing)
                    .environment(\.pageActive, showing)
                    .transition(entry.kind == .nowPlaying
                                ? AnyTransition.move(edge: .bottom)
                                : AnyTransition.opacity.combined(with: .offset(x: 48)))
                    .zIndex(1)
            }
            BottomFloat(top: top?.kind)
                .zIndex(2)
            GlassMenuHost()
                .zIndex(3)
            DialogHost()
                .zIndex(4)
                .animation(.spring(response: 0.3, dampingFraction: 0.85), value: model.dialog?.id)
            DevicesSheetHost()
                .zIndex(5)
        }
        .coordinateSpace(.named("window"))
        .animation(.easeOut(duration: 0.15), value: model.menu?.id)
    }
}

/// The three tabs under their shared header. A tab is made the first time it's opened, then kept.
struct TabsView: View {
    @EnvironmentObject var model: AppModel
    @Environment(\.pageActive) private var active
    @State private var visited: Set<Tab> = []

    var body: some View {
        VStack(spacing: 0) {
            header
            ZStack {
                ForEach(Tab.allCases) { t in
                    if model.tab == t || visited.contains(t) {
                        content(t)
                            .frame(maxWidth: .infinity, maxHeight: .infinity)
                            .opacity(model.tab == t ? 1 : 0)
                            .allowsHitTesting(model.tab == t)
                            .environment(\.pageActive, active && model.tab == t)
                    }
                }
            }
        }
        .onAppear { visited.insert(model.tab) }
        .onChange(of: model.tab) { _, t in visited.insert(t) }
    }

    @ViewBuilder
    private var header: some View {
        switch model.tab {
        case .media:
            Header(title: "Media", onSettings: { model.open(.settings("media")) }, showRefresh: true,
                   refreshing: model.refreshing) { Task { await model.refresh() } }
        case .music:
            // On the Music tab, Refresh copies the music library again (only what changed); Stats is beside it.
            Header(title: "Music", onDeck: openDeck, onStats: openStats, onSettings: { model.open(.settings("music")) },
                   showRefresh: model.musicAccount != nil,
                   refreshing: model.syncing) { Task { await model.syncMusic() } }
        case .profile:
            Header(title: "Profile", onSettings: nil, showRefresh: false)
        }
    }

    /// The DJ Deck, when there's a music library to play from.
    private var openDeck: (() -> Void)? {
        guard model.musicAccount != nil else { return nil }
        let model = self.model
        return { model.open(.djDeck) }
    }

    /// The Stats page, when there's a music library to count.
    private var openStats: (() -> Void)? {
        guard model.musicAccount != nil else { return nil }
        let model = self.model
        return { model.open(.stats("")) }
    }

    @ViewBuilder
    private func content(_ t: Tab) -> some View {
        switch t {
        case .media: MediaTab()
        case .music: MusicTab()
        case .profile: ProfileTab()
        }
    }
}

/// A page opened over the tabs.
struct PageView: View {
    let entry: PageEntry

    var body: some View {
        switch entry.kind {
        case .album(let id): AlbumPage(albumId: id)
        case .artist(let id): ArtistPage(artistId: id)
        case .playlist(let id, let name): PlaylistPage(playlistId: id, title: name)
        case .genre(let family, let name): GenrePage(family: family, name: name)
        case .mix(let mix): MixPage(mix: mix)
        case .details(let account, let item, let season): DetailsPage(accountId: account, itemId: item, initialSeason: season)
        case .library(let account, let parent, let title): LibraryPage(accountId: account, parentId: parent, title: title)
        case .queue: QueuePage()
        case .nowPlaying: NowPlayingPage()
        case .settings(let kind): TabSettingsPage(kind: kind)
        case .stats(let focus): StatsPage(focus: focus)
        case .adventure: AdventurePage()
        case .djDeck: DjDeckPage()
        }
    }
}

/// The mini player (while music plays) above the tab bar (on the tabs), centred: floating glass capsules of the
/// same width and height.
struct BottomFloat: View {
    @EnvironmentObject var model: AppModel
    @ObservedObject private var connect = ConnectModel.shared
    let top: PageKind?

    var body: some View {
        // Another device playing while this Mac isn't: the mini player shows that device's song.
        let elsewhere = connect.elsewhere(playingHere: model.playing)
        let mini = (model.song != nil || elsewhere != nil) && top != .nowPlaying && top != .queue && top != .djDeck
        let tabs = top == nil
        VStack(spacing: 8) {
            if mini {
                Group {
                    if let elsewhere { RemoteMiniPlayer(device: elsewhere) } else { MiniPlayer() }
                }
                .transition(.move(edge: .bottom).combined(with: .opacity))
            }
            if tabs {
                GlassTabBar()
                    .transition(.move(edge: .bottom).combined(with: .opacity))
            }
        }
        .frame(maxWidth: G.barMaxWidth)
        .padding(.horizontal, 16)
        .padding(.bottom, 14)
        .animation(.spring(response: 0.42, dampingFraction: 0.86), value: mini)
        .animation(.spring(response: 0.42, dampingFraction: 0.86), value: tabs)
        .animation(.spring(response: 0.35, dampingFraction: 0.8), value: model.barCompact)
    }
}

/// The tab bar: a floating capsule of glass. The chosen tab is full white and semibold, the others dimmer; a lens
/// follows the pointer. While a page scrolls down it shrinks to its icons.
struct GlassTabBar: View {
    @EnvironmentObject var model: AppModel
    @State private var hover: Tab?
    @Namespace private var lens

    var body: some View {
        let compact = model.barCompact
        HStack(spacing: 0) {
            ForEach(Tab.allCases) { t in
                TabBarItem(tab: t, chosen: t == model.tab, compact: compact, hovered: hover == t, lens: lens) {
                    model.choose(t)
                }
                .onHover { on in
                    withAnimation(.spring(response: 0.32, dampingFraction: 0.8)) {
                        if on { hover = t } else if hover == t { hover = nil }
                    }
                }
            }
        }
        .padding(4)
        .frame(height: compact ? G.barHeightCompact : G.barHeight)
        .floatingGlass(Capsule())
    }
}

struct TabBarItem: View {
    let tab: Tab
    let chosen: Bool
    let compact: Bool
    let hovered: Bool
    let lens: Namespace.ID
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            VStack(spacing: 2) {
                Image(systemName: tab.icon)
                    .font(.system(size: compact ? 18 : 20, weight: .semibold))
                    .frame(height: compact ? 22 : 24)
                if !compact {
                    Text(tab.title).font(.system(size: 10.5, weight: chosen ? .semibold : .medium)).lineLimit(1)
                }
            }
            .foregroundStyle(chosen ? G.text : G.text.opacity(0.62))
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .background {
                if hovered {
                    Capsule().fill(Color.white.opacity(0.12))
                        .overlay(GlassEdge(shape: Capsule(), strength: 1.0))
                        .matchedGeometryEffect(id: "lens", in: lens)
                }
            }
            .contentShape(Capsule())
            .animation(.easeOut(duration: 0.2), value: chosen)
        }
        .buttonStyle(PressStyle())
        .help(tab.title)
        .accessibilityLabel(tab.title)
    }
}

/// The song playing, floating over the bottom: its cover round, the song and who it's by, play/pause and next, a
/// thin line for how far in. Click for Now playing.
struct MiniPlayer: View {
    @EnvironmentObject var model: AppModel
    @State private var hovering = false

    var body: some View {
        let song = model.song ?? [:]
        let h = model.barCompact ? G.barHeightCompact : G.barHeight
        HStack(spacing: 0) {
            MusicCover(url: song.image, size: h - 12, round: true)
            VStack(alignment: .leading, spacing: 1) {
                Text(song.s("name")).font(.bodyMedium).fontWeight(.semibold).foregroundStyle(G.text).lineLimit(1)
                Text(song.artistLine).font(.bodySmall).foregroundStyle(G.dim).lineLimit(1)
            }
            .padding(.horizontal, 12)
            .frame(maxWidth: .infinity, alignment: .leading)
            MiniButton(icon: model.playing ? "pause.fill" : "play.fill", label: model.playing ? "Pause" : "Play") {
                model.command("music.toggle")
            }
            MiniButton(icon: "forward.fill", label: "Next", enabled: model.music.b("hasNext")) {
                model.command("music.next")
            }
        }
        .padding(.leading, 7).padding(.trailing, 6).padding(.vertical, 6)
        .frame(height: h)
        .overlay(alignment: .bottom) {
            MiniProgress().padding(.horizontal, 28).padding(.bottom, 3)
        }
        .floatingGlass(Capsule())
        .brightness(hovering ? 0.03 : 0)
        .scaleEffect(hovering ? 1.012 : 1)
        .animation(G.hover, value: hovering)
        .onHover { hovering = $0 }
        .onTapGesture { model.open(.nowPlaying) }
        .contextMenu {
            Button(model.playing ? "Pause" : "Play") { model.command("music.toggle") }
            Button("Next") { model.command("music.next") }
            Button("Previous") { model.command("music.previous") }
            Divider()
            Button("Now Playing") { model.open(.nowPlaying) }
            Button("Queue") { model.open(.queue) }
        }
        .help("Now playing")
    }
}

/// How far into the song: a 2 pt line, its track faint.
struct MiniProgress: View {
    @EnvironmentObject var model: AppModel

    var body: some View {
        TimelineView(.periodic(from: .now, by: 0.5)) { _ in
            let d = model.music.d("durationMs")
            let f = d > 0 ? min(1, max(0, model.position() / d)) : 0
            GeometryReader { g in
                ZStack(alignment: .leading) {
                    Capsule().fill(G.text.opacity(0.12))
                    Capsule().fill(G.accent).frame(width: g.size.width * f)
                }
            }
            .frame(height: 2)
        }
        .allowsHitTesting(false)
    }
}

struct MiniButton: View {
    let icon: String
    var label = ""
    var enabled = true
    let action: () -> Void
    @State private var hovering = false

    var body: some View {
        Button(action: action) {
            Image(systemName: icon).font(.system(size: 18, weight: .semibold))
                .foregroundStyle(G.text.opacity(enabled ? 1 : 0.35))
                .frame(width: 42, height: 42)
                .background(Circle().fill(Color.white.opacity(hovering && enabled ? 0.10 : 0)))
                .contentShape(Circle())
        }
        .buttonStyle(PressStyle())
        .disabled(!enabled)
        .onHover { hovering = $0 }
        .help(label)
        .accessibilityLabel(label)
    }
}
