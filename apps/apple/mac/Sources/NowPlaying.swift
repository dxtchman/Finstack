import SwiftUI

/// The full player: the cover large over its own colours, the song, the controls, and what plays when the queue
/// runs out (the phone's hold-the-repeat-button radios).
struct NowPlaying: View {
    @EnvironmentObject var model: AppModel
    @Environment(\.dismiss) private var dismiss
    @State private var modes: [JSON] = []
    @State private var mode = "off"

    private static let icons = ["off": "repeat", "sonic": "waveform", "similar": "point.3.connected.trianglepath.dotted",
                                "continuous": "infinity", "album": "square.stack", "reshuffle": "shuffle", "random": "dice"]

    var body: some View {
        let song = model.song ?? [:]
        let m = model.music
        ZStack {
            Artwork(url: song.image, radius: 0).blur(radius: 60).opacity(0.35).ignoresSafeArea()
            Color.black.opacity(0.45).ignoresSafeArea()
            HStack(spacing: 48) {
                Artwork(url: song.image, radius: 24).frame(width: 380, height: 380).shadow(radius: 30)
                VStack(alignment: .leading, spacing: 14) {
                    Text(song.s("name")).font(.largeTitle.bold()).lineLimit(2)
                    Text(song.artistLine).font(.title3).foregroundStyle(.secondary)
                    Text(song.s("album")).foregroundStyle(.secondary)
                    HStack(spacing: 24) {
                        Button { model.player("music.previous") } label: { Image(systemName: "backward.fill").font(.title) }.buttonStyle(.plain)
                        Button { model.player("music.toggle") } label: {
                            Image(systemName: m.b("playing") ? "pause.fill" : "play.fill").font(.largeTitle)
                                .frame(width: 72, height: 72).background(.white, in: Circle()).foregroundStyle(.black)
                        }.buttonStyle(.plain)
                        Button { model.player("music.next") } label: { Image(systemName: "forward.fill").font(.title) }.buttonStyle(.plain)
                    }
                    .padding(.vertical, 8)
                    Text("When the queue runs out").font(.caption).foregroundStyle(.secondary)
                    HStack(spacing: 8) {
                        radio("off", "Off")
                        ForEach(Array(modes.enumerated()), id: \.offset) { _, md in radio(md.s("id"), md.s("title")) }
                    }
                    Button {
                        model.showPlayer = false
                        model.detail = Detail(kind: "sonic", id: song.id, title: "\(song.s("name")) sonic radio")
                    } label: { Label("Sonic radio from this song", systemImage: "waveform") }
                }
                .frame(maxWidth: 460, alignment: .leading)
            }
            .padding(40)
        }
        .overlay(alignment: .topLeading) {
            Button { dismiss() } label: { Image(systemName: "chevron.down").font(.title2).padding(10) }
                .buttonStyle(.plain).glassCapsule().padding(16)
        }
        .task {
            let r = try? await Core.shared.obj("music.radioModes")
            modes = r?.a("modes") ?? []
            mode = r?.s("mode") ?? "off"
        }
    }

    /// A radio: picking one turns repeat off (a radio only runs without it).
    private func radio(_ id: String, _ title: String) -> some View {
        Button {
            _ = Core.shared.callNow("music.settings.set", ["radioMode": id])
            if id != "off", model.music.s("repeat") != "off" { model.player("music.setRepeat", ["mode": "off"]) }
            mode = id
        } label: {
            Label(title, systemImage: Self.icons[id] ?? "dot.radiowaves.left.and.right").font(.callout.weight(.semibold))
                .padding(.horizontal, 12).padding(.vertical, 7)
                .foregroundStyle(mode == id ? Color.black : Color.primary)
                .background(mode == id ? AnyShapeStyle(Color.white) : AnyShapeStyle(.white.opacity(0.1)), in: Capsule())
        }
        .buttonStyle(.plain)
    }
}
