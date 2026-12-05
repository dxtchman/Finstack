import SwiftUI

/// The sidebar: the DJ up top, Media, Music's sections and Settings, and who's signed in.
struct Sidebar: View {
    @EnvironmentObject var model: AppModel

    var body: some View {
        List(selection: Binding(get: { model.detail == nil ? model.page : nil }, set: { if let p = $0 { model.open(p) } })) {
            Section {
                DjButton().listRowInsets(EdgeInsets(top: 4, leading: 8, bottom: 10, trailing: 8)).listRowSeparator(.hidden)
                ForEach([Page.media, .forYou, .search]) { p in Label(p.title, systemImage: p.symbol).tag(Optional(p)) }
            }
            Section("Your music") {
                ForEach(Page.library) { p in Label(p.title, systemImage: p.symbol).tag(Optional(p)) }
            }
            Section("More") {
                Label(Page.settings.title, systemImage: Page.settings.symbol).tag(Optional(Page.settings))
            }
        }
        .listStyle(.sidebar)
        .safeAreaInset(edge: .bottom) {
            if let a = model.accounts.first {
                Text("\(a.s("userName")) on \(a.o("server").s("name"))").font(.caption).foregroundStyle(.secondary)
                    .lineLimit(1).frame(maxWidth: .infinity, alignment: .leading).padding(12)
            }
        }
    }
}

/// The DJ, front and centre.
struct DjButton: View {
    @EnvironmentObject var model: AppModel
    var body: some View {
        let on = model.music.b("dj")
        Button {
            model.player("music.dj", ["accountId": model.musicAccount, "on": !on])
        } label: {
            HStack(spacing: 10) {
                Image(systemName: "sparkles").font(.title3)
                VStack(alignment: .leading, spacing: 1) {
                    Text(on ? "DJ is on" : "DJ").font(.headline)
                    Text(on ? "Click to stop" : "Music picked for you").font(.caption).opacity(0.85)
                }
                Spacer(minLength: 0)
            }
            .foregroundStyle(.white).padding(.horizontal, 14).padding(.vertical, 10)
            .background(LinearGradient(colors: [Color(hex: "#AA5CC3"), Color(hex: "#5B2C9F")], startPoint: .leading, endPoint: .trailing),
                        in: RoundedRectangle(cornerRadius: 14, style: .continuous))
        }
        .buttonStyle(.plain)
    }
}
