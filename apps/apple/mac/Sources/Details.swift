import AppKit
import SwiftUI

/// One item's page: a film, show, season, episode, collection or person. A show opens at the season with its next
/// episode (or the one asked for).
struct DetailsPage: View {
    @EnvironmentObject var model: AppModel
    let accountId: String
    let itemId: String
    let initialSeason: String
    @State private var item: JSON?
    @State private var error: String?
    @State private var seasons: [JSON] = []
    @State private var season = ""
    @State private var episodes: [JSON] = []
    @State private var episodesLoading = false
    @State private var nextUp: JSON?
    @State private var similar: [JSON] = []
    @State private var children: [JSON] = []
    @State private var personMovies: [JSON] = []
    @State private var personShows: [JSON] = []

    var body: some View {
        ZStack(alignment: .topLeading) {
            if let item {
                PageScroll {
                    LazyVStack(alignment: .leading, spacing: 0) {
                        top(item)
                        rest(item)
                        BottomRoom(tabs: false)
                    }
                }
                .transition(.opacity)
            } else if let error {
                VStack(spacing: 10) {
                    Text(error).font(.bodyMedium).foregroundStyle(G.error).multilineTextAlignment(.center)
                    Button { Task { await reload() } } label: { Text("Try again").font(.labelLarge).foregroundStyle(G.accent) }
                        .buttonStyle(PressStyle())
                }
                .padding(32)
                .frame(maxWidth: .infinity, maxHeight: .infinity)
            } else {
                ProgressView().tint(G.accent).frame(maxWidth: .infinity, maxHeight: .infinity)
            }
            BackButton().padding(.leading, 12).padding(.top, 10)
        }
        .animation(.easeOut(duration: 0.25), value: item?.id)
        .task {
            if season.isEmpty { season = initialSeason }
            await reload()
        }
        .onChange(of: model.watchVersion) { _, _ in Task { await reload() } }
    }

    /// The backdrop, what it is, Play and the rest of the buttons, what it's about.
    @ViewBuilder
    private func top(_ item: JSON) -> some View {
        DetailsHero(item: item)
        DetailsFacts(item: item)
        if item.s("type") != "person" {
            DetailsActions(item: item, nextUp: nextUp,
                           onPlayed: { setPlayed(item, !item.userData.b("played")) },
                           onFavorite: { setFavorite(item, !item.userData.b("favorite")) })
        }
        DetailsAbout(item: item)
        if item.isPlayable { DetailsTracks(item: item) }
    }

    /// Seasons and episodes, what's in a collection, a person's films and shows, the cast, more like it.
    @ViewBuilder
    private func rest(_ item: JSON) -> some View {
        if item.s("type") == "series" { seriesPart }
        if item.s("type") == "boxset" {
            ItemRow(title: "In this collection", items: children) { model.openItem($0) }
        }
        if item.s("type") == "person" {
            ItemRow(title: "Movies", items: personMovies) { model.openItem($0) }
            ItemRow(title: "Shows", items: personShows) { model.openItem($0) }
        }
        CastRow(accountId: accountId, people: item.a("people"))
        ItemRow(title: "More like this", items: similar) { model.openItem($0) }
    }

    @ViewBuilder
    private var seriesPart: some View {
        if seasons.count > 1 {
            ScrollView(.horizontal, showsIndicators: false) {
                HStack(spacing: 8) {
                    ForEach(Array(seasons.enumerated()), id: \.offset) { _, s in
                        SeasonChip(title: s.s("name"), selected: s.id == season) { Task { await chooseSeason(s.id) } }
                    }
                }
                .padding(.horizontal, 24)
            }
            .padding(.top, 20).padding(.bottom, 6)
        } else if let only = seasons.first {
            SectionHeader(only.s("name")).padding(.leading, 8)
        }
        if episodesLoading {
            Spinner().padding(.vertical, 12)
        } else {
            ForEach(Array(episodes.enumerated()), id: \.offset) { _, ep in
                EpisodeRow(episode: ep, open: { model.openItem(ep) }, play: { model.watch(ep) })
            }
        }
    }

    /// Everything again: after the player closes, positions and watched marks have changed.
    private func reload() async {
        let loaded: JSON
        do {
            loaded = try await Core.shared.obj("items.get", ["accountId": accountId, "id": itemId])
        } catch {
            if item == nil { self.error = error.localizedDescription }
            return
        }
        error = nil
        item = loaded
        do {
            switch loaded.s("type") {
            case "series":
                let next = try await Core.shared.obj("tv.nextUp", ["accountId": accountId, "seriesId": itemId]).o("item")
                nextUp = next.isEmpty ? nil : next
                seasons = try await Core.shared.obj("tv.seasons", ["accountId": accountId, "seriesId": itemId]).a("items")
                let ids = seasons.map { $0.id }
                var pick = ""
                if ids.contains(season) {
                    pick = season
                } else if let s = nextUp?.s("seasonId"), ids.contains(s) {
                    pick = s
                } else if let s = seasons.first(where: { $0.i("index") > 0 }) {
                    pick = s.id
                } else {
                    pick = ids.first ?? ""
                }
                await chooseSeason(pick)
            case "boxset":
                children = try await Core.shared.obj("items.list", ["accountId": accountId, "parentId": itemId, "recursive": false,
                                                                    "sortBy": "premiereDate"]).a("items")
            case "person":
                personMovies = try await Core.shared.obj("items.list", ["accountId": accountId, "personId": itemId, "types": ["movie"],
                                                                        "sortBy": "premiereDate", "descending": true]).a("items")
                personShows = try await Core.shared.obj("items.list", ["accountId": accountId, "personId": itemId, "types": ["series"],
                                                                       "sortBy": "premiereDate", "descending": true]).a("items")
            default:
                break
            }
            if loaded.s("type") == "movie" || loaded.s("type") == "series" {
                similar = try await Core.shared.obj("items.similar", ["accountId": accountId, "id": itemId]).a("items")
            }
        } catch {
            // The page still shows the item itself.
        }
    }

    private func chooseSeason(_ id: String) async {
        season = id
        guard !id.isEmpty else {
            episodes = []
            return
        }
        episodesLoading = true
        episodes = (try? await Core.shared.obj("tv.episodes", ["accountId": accountId, "seriesId": itemId, "seasonId": id]))?.a("items") ?? []
        episodesLoading = false
    }

    private func setPlayed(_ target: JSON, _ played: Bool) {
        Task {
            do {
                _ = try await Core.shared.obj("items.setPlayed", ["accountId": accountId, "id": target.id, "played": played])
                await reload()
            } catch { model.say(error.localizedDescription) }
        }
    }

    private func setFavorite(_ target: JSON, _ favorite: Bool) {
        Task {
            do {
                _ = try await Core.shared.obj("items.setFavorite", ["accountId": accountId, "id": target.id, "favorite": favorite])
                await reload()
            } catch { model.say(error.localizedDescription) }
        }
    }
}

/// The cast and crew as round photos.
struct CastRow: View {
    @EnvironmentObject var model: AppModel
    let accountId: String
    let people: [JSON]

    var body: some View {
        if !people.isEmpty {
            VStack(alignment: .leading, spacing: 0) {
                SectionHeader("Cast and crew")
                SideRow(count: people.count, cardWidth: 96, artRatio: 0.875, spacing: 8) { i, w in
                    PersonCard(name: people[i].s("name"), role: people[i].s("role").isEmpty ? people[i].s("type") : people[i].s("role"),
                               image: URL(string: people[i].s("image")), size: w) {
                        if !people[i].id.isEmpty { model.open(.details(accountId, people[i].id, "")) }
                    }
                }
            }
        }
    }
}

/// The backdrop, fading into the page, with the logo (or the title) over it. A person gets their photo.
struct DetailsHero: View {
    @Environment(\.pageWidth) private var pageWidth
    let item: JSON

    var body: some View {
        if item.s("type") == "person" {
            VStack {
                RemoteImage(url: item.image, placeholder: "person.fill")
                    .frame(width: 150, height: 150)
                    .clipShape(Circle())
                    .shadow(color: .black.opacity(0.4), radius: 14, x: 0, y: 6)
                Text(item.s("name")).font(.headlineSmall).foregroundStyle(G.text).padding(.top, 12)
            }
            .frame(maxWidth: .infinity)
            .padding(.top, 64)
        } else {
            let h = min(max(pageWidth / 2.3, 320), 560)
            let i = item.o("images")
            let art = [i.s("backdrop"), i.s("thumb"), i.s("primary")].first { !$0.isEmpty } ?? ""
            ZStack(alignment: .bottomLeading) {
                RemoteImage(url: URL(string: art), placeholder: nil)
                    .frame(height: h)
                    .mask(LinearGradient(stops: [
                        .init(color: .black, location: 0),
                        .init(color: .black, location: 0.55),
                        .init(color: .clear, location: 1),
                    ], startPoint: .top, endPoint: .bottom))
                LinearGradient(stops: [
                    .init(color: .black.opacity(0.35), location: 0),
                    .init(color: .clear, location: 0.35),
                ], startPoint: .top, endPoint: .bottom)
                .frame(height: h)
                LogoImage(url: item.logo, name: item.s("name"), height: 110, maxWidth: 440, font: .system(size: 30, weight: .bold))
                    .padding(.horizontal, 24).padding(.bottom, 8)
            }
            .frame(height: h)
            .clipped()
        }
    }
}

/// The show and episode for an episode, the facts line and the genres.
struct DetailsFacts: View {
    @EnvironmentObject var model: AppModel
    let item: JSON

    var body: some View {
        VStack(alignment: .leading, spacing: 4) {
            if item.isEpisode {
                Button {
                    if !item.s("seriesId").isEmpty { model.open(.details(item.s("accountId"), item.s("seriesId"), item.s("seasonId"))) }
                } label: {
                    Text([item.s("seriesName"), item.episodeLabel].filter { !$0.isEmpty }.joined(separator: " · "))
                        .font(.titleSmall).foregroundStyle(G.accent)
                }
                .buttonStyle(PressStyle(scale: 0.98))
                .hoverGlow()
            }
            if !item.factsLine.isEmpty {
                Text(item.factsLine).font(.bodyMedium).foregroundStyle(G.dim)
            }
            let genres = item["genres"] as? [String] ?? []
            if !genres.isEmpty {
                Text(genres.joined(separator: ", ")).font(.bodySmall).foregroundStyle(G.dim)
            }
        }
        .padding(.horizontal, 24).padding(.top, 4)
    }
}

/// Play (or Resume, or a show's next episode), from the start, Watched and Favourite.
struct DetailsActions: View {
    @EnvironmentObject var model: AppModel
    let item: JSON
    let nextUp: JSON?
    let onPlayed: () -> Void
    let onFavorite: () -> Void

    var body: some View {
        let target: JSON? = item.isPlayable ? item : (item.s("type") == "series" ? nextUp : nil)
        VStack(alignment: .leading, spacing: 8) {
            if let target {
                if target.progress > 0 {
                    ProgressLine(progress: target.progress).frame(width: 320).clipShape(Capsule())
                }
                HStack(spacing: 10) {
                    let label = target.id == item.id ? target.playLabel : "\(target.episodeLabel)  \(target.playLabel)".trimmingCharacters(in: .whitespaces)
                    WhitePill(text: label, icon: "play.fill", height: 46) { model.watch(target) }
                        .frame(minWidth: 220, alignment: .leading)
                    if target.userData.i("positionMs") > 0 {
                        GlassCircleButton(icon: "arrow.counterclockwise", size: 46, label: "Play from the start") {
                            model.watch(target, fromStart: true)
                        }
                    }
                }
            }
            HStack(spacing: 8) {
                let played = item.userData.b("played")
                let fav = item.userData.b("favorite")
                GlassPill(text: played ? "Watched" : "Mark watched", icon: played ? "checkmark.circle.fill" : "checkmark.circle", action: onPlayed)
                GlassPill(text: fav ? "Favourite" : "Add to favourites", icon: fav ? "heart.fill" : "heart", action: onFavorite)
            }
        }
        .padding(.horizontal, 24).padding(.vertical, 14)
    }
}

/// The tagline, what it's about (click for all of it), and who made it.
struct DetailsAbout: View {
    let item: JSON
    @State private var expanded = false

    var body: some View {
        let people = item.a("people")
        let directors = people.filter { $0.s("type") == "Director" }.map { $0.s("name") }
        let writers = people.filter { $0.s("type") == "Writer" }.map { $0.s("name") }
        let studios = item["studios"] as? [String] ?? []
        VStack(alignment: .leading, spacing: 6) {
            if !item.s("tagline").isEmpty {
                Text(item.s("tagline")).font(.titleSmall).foregroundStyle(G.text)
            }
            if !item.s("overview").isEmpty {
                Text(item.s("overview")).font(.bodyMedium).foregroundStyle(G.dim)
                    .lineLimit(expanded ? nil : 4)
                    .fixedSize(horizontal: false, vertical: true)
                    .contentShape(Rectangle())
                    .onTapGesture { withAnimation(.easeOut(duration: 0.2)) { expanded.toggle() } }
                    .help(expanded ? "Show less" : "Show more")
            }
            if !directors.isEmpty { Credit(label: "Directed by", value: directors.joined(separator: ", ")) }
            if !writers.isEmpty { Credit(label: "Written by", value: writers.joined(separator: ", ")) }
            if !studios.isEmpty { Credit(label: "Studio", value: studios.joined(separator: ", ")) }
        }
        .frame(maxWidth: 820, alignment: .leading)
        .padding(.horizontal, 24)
    }
}

struct Credit: View {
    let label: String
    let value: String

    var body: some View {
        (Text("\(label)  ").foregroundColor(G.dim) + Text(value).foregroundColor(G.text))
            .font(.bodySmall)
            .padding(.top, 2)
    }
}

/// What's in the file: picture, sound and subtitle tracks (they're chosen in the player).
struct DetailsTracks: View {
    let item: JSON

    var body: some View {
        if let source = item.a("mediaSources").first {
            let streams = source.a("streams")
            let video = streams.first { $0.s("kind") == "video" }
            let audio = streams.filter { $0.s("kind") == "audio" }
            let subs = streams.filter { $0.s("kind") == "subtitle" }
            VStack(alignment: .leading, spacing: 0) {
                if let video { Credit(label: "Picture", value: trackTitle(video)) }
                if let main = audio.first(where: { $0.b("default") }) ?? audio.first {
                    Credit(label: "Sound", value: trackTitle(main) + (audio.count > 1 ? "  (+\(audio.count - 1) more)" : ""))
                }
                if !subs.isEmpty { Credit(label: "Subtitles", value: subs.map { trackTitle($0) }.joined(separator: ", ")) }
                if item.a("mediaSources").count > 1 { Credit(label: "Versions", value: String(item.a("mediaSources").count)) }
            }
            .padding(.horizontal, 24).padding(.vertical, 12)
        }
    }

    private func trackTitle(_ s: JSON) -> String {
        if !s.s("displayTitle").isEmpty { return s.s("displayTitle") }
        return [s.s("language"), s.s("codec").uppercased()].filter { !$0.isEmpty }.joined(separator: " · ")
    }
}

/// A season to pick: white when chosen.
struct SeasonChip: View {
    let title: String
    let selected: Bool
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            Text(title).font(.labelLarge).foregroundStyle(selected ? G.onAccent : G.text)
                .padding(.horizontal, 16).padding(.vertical, 8)
                .background(Capsule().fill(selected ? G.accent : G.surfaceHigh))
                .contentShape(Capsule())
        }
        .buttonStyle(PressStyle())
        .hoverGlow()
        .animation(.easeOut(duration: 0.18), value: selected)
    }
}

/// An episode: its still (click to play), number and name, length, and what happens.
struct EpisodeRow: View {
    let episode: JSON
    let open: () -> Void
    let play: () -> Void
    @State private var hovering = false

    var body: some View {
        HStack(alignment: .top, spacing: 14) {
            Button(action: play) {
                Color.clear
                    .frame(width: 220, height: 124)
                    .overlay { RemoteImage(url: episode.wideURL, placeholder: "tv") }
                    .overlay {
                        Image(systemName: "play.fill").font(.system(size: 16, weight: .bold)).foregroundStyle(.white)
                            .frame(width: 40, height: 40)
                            .background(Circle().fill(Color.black.opacity(hovering ? 0.55 : 0.35)))
                    }
                    .overlay(alignment: .topTrailing) { WatchedBadge(item: episode).padding(6) }
                    .overlay(alignment: .bottom) {
                        if episode.progress > 0 { ProgressLine(progress: episode.progress) }
                    }
                    .clipShape(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
                    .hoverLift(1.03)
            }
            .buttonStyle(PressStyle(scale: 0.97))
            .help("Play")
            VStack(alignment: .leading, spacing: 2) {
                Text(number + episode.s("name")).font(.titleSmall).foregroundStyle(G.text).lineLimit(2)
                if !formatRuntime(episode.d("runtimeMs")).isEmpty {
                    Text(formatRuntime(episode.d("runtimeMs"))).font(.bodySmall).foregroundStyle(G.dim)
                }
                if !episode.s("overview").isEmpty {
                    Text(episode.s("overview")).font(.bodySmall).foregroundStyle(G.dim).lineLimit(3).padding(.top, 2)
                }
            }
            .frame(maxWidth: 680, alignment: .leading)
            Spacer(minLength: 0)
        }
        .padding(.horizontal, 24).padding(.vertical, 8)
        .background(RoundedRectangle(cornerRadius: 16, style: .continuous).fill(Color.white.opacity(hovering ? 0.04 : 0)).padding(.horizontal, 12))
        .contentShape(Rectangle())
        .onHover { hovering = $0 }
        .onTapGesture(perform: open)
    }

    private var number: String {
        guard episode["index"] != nil else { return "" }
        let i = episode.i("index"), end = episode.i("indexEnd")
        return end > i ? "\(i)–\(end). " : "\(i). "
    }
}
