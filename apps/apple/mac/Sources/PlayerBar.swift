import Combine
import SwiftUI

/// The player bar along the bottom: the song (click for the full player), the controls with the seek bar in the
/// middle, the radio and volume on the right.
struct PlayerBar: View {
    @EnvironmentObject var model: AppModel
    @State private var position: Double = 0
    @State private var seeking = false
    private let tick = Timer.publish(every: 0.5, on: .main, in: .common).autoconnect()

    var body: some View {
        let m = model.music
        let song = model.song ?? [:]
        let duration = Double(max(1, m.i("durationMs")))
        HStack(spacing: 18) {
            Button { model.showPlayer = true } label: {
                HStack(spacing: 12) {
                    Artwork(url: song.image, radius: 10).frame(width: 56, height: 56)
                    VStack(alignment: .leading, spacing: 2) {
                        Text(song.s("name")).font(.headline).lineLimit(1)
                        Text(song.artistLine).font(.subheadline).foregroundStyle(.secondary).lineLimit(1)
                    }
                }
                .frame(maxWidth: 300, alignment: .leading)
                .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            VStack(spacing: 4) {
                HStack(spacing: 18) {
                    control("shuffle", on: m.b("shuffle")) { model.player("music.setShuffle", ["on": !m.b("shuffle")]) }
                    control("backward.fill") { model.player("music.previous") }
                    Button { model.player("music.toggle") } label: {
                        Image(systemName: m.b("playing") ? "pause.fill" : "play.fill").font(.title2)
                            .frame(width: 44, height: 44).background(.white, in: Circle()).foregroundStyle(.black)
                    }.buttonStyle(.plain)
                    control("forward.fill") { model.player("music.next") }
                    control(m.s("repeat") == "one" ? "repeat.1" : "repeat", on: m.s("repeat") != "off" && !m.s("repeat").isEmpty) {
                        let next = m.s("repeat") == "off" || m.s("repeat").isEmpty ? "all" : m.s("repeat") == "all" ? "one" : "off"
                        model.player("music.setRepeat", ["mode": next])
                    }
                }
                HStack(spacing: 8) {
                    Text(clock(Int(position))).font(.caption.monospacedDigit()).foregroundStyle(.secondary).frame(width: 44, alignment: .trailing)
                    Slider(value: $position, in: 0...duration) { editing in
                        seeking = editing
                        if !editing { model.player("music.seek", ["positionMs": Int(position)]) }
                    }
                    .controlSize(.small)
                    Text("-" + clock(Int(duration - position))).font(.caption.monospacedDigit()).foregroundStyle(.secondary).frame(width: 48, alignment: .leading)
                }
            }
            .frame(maxWidth: 520)
            HStack(spacing: 8) {
                Image(systemName: "speaker.wave.2.fill").foregroundStyle(.secondary)
                Slider(value: Binding(get: { m["volume"] == nil ? 1 : m.d("volume") },
                                      set: { v in _ = Core.shared.callNow("music.settings.set", ["volume": v]) }), in: 0...1)
                    .frame(width: 110).controlSize(.small)
            }
            .frame(maxWidth: 300, alignment: .trailing)
        }
        .padding(.horizontal, 16).padding(.vertical, 10)
        .glass(22)
        .onAppear { position = Double(m.i("positionMs")) }
        .onChange(of: m.i("positionMs")) { _, v in if !seeking { position = Double(v) } }
        .onReceive(tick) { _ in
            if model.music.b("playing") && !seeking { position = min(duration, position + 500) }
        }
    }

    private func control(_ symbol: String, on: Bool = false, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Image(systemName: symbol).font(.body).foregroundStyle(on ? Color.accentColor : .primary).frame(width: 28, height: 28)
        }.buttonStyle(.plain)
    }
}
