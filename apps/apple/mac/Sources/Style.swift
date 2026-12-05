import SwiftUI

/// The Glass look on the Mac: Apple's own Liquid Glass on macOS 26, its frosted materials before that.
extension View {
    @ViewBuilder
    func glass(_ radius: CGFloat = 18) -> some View {
        #if compiler(>=6.2)
        if #available(macOS 26.0, *) {
            self.glassEffect(.regular, in: RoundedRectangle(cornerRadius: radius, style: .continuous))
        } else {
            self.background(.ultraThinMaterial, in: RoundedRectangle(cornerRadius: radius, style: .continuous))
        }
        #else
        self.background(.ultraThinMaterial, in: RoundedRectangle(cornerRadius: radius, style: .continuous))
        #endif
    }

    @ViewBuilder
    func glassCapsule() -> some View {
        #if compiler(>=6.2)
        if #available(macOS 26.0, *) {
            self.glassEffect(.regular, in: Capsule())
        } else {
            self.background(.ultraThinMaterial, in: Capsule())
        }
        #else
        self.background(.ultraThinMaterial, in: Capsule())
        #endif
    }
}

/// Jellyfin's purple from the top and blue from the bottom over near black (the phone's default backdrop), or
/// one of the others.
struct Backdrop: View {
    @ObservedObject var model = AppModel.shared
    static let choices: [(String, String, [Color])] = [
        ("jellyfin", "Jellyfin", [Color(red: 0.16, green: 0.07, blue: 0.25), Color(red: 0.03, green: 0.03, blue: 0.05), Color(red: 0.02, green: 0.16, blue: 0.25)]),
        ("midnight", "Midnight", [.black, .black, .black]),
        ("aurora", "Aurora", [Color(red: 0.04, green: 0.24, blue: 0.18), Color(red: 0.02, green: 0.03, blue: 0.04), Color(red: 0.11, green: 0.08, blue: 0.31)]),
        ("sunset", "Sunset", [Color(red: 0.29, green: 0.1, blue: 0.17), Color(red: 0.04, green: 0.02, blue: 0.03), Color(red: 0.29, green: 0.16, blue: 0.06)]),
        ("ocean", "Ocean", [Color(red: 0.03, green: 0.15, blue: 0.25), Color(red: 0.02, green: 0.03, blue: 0.05), Color(red: 0.04, green: 0.23, blue: 0.23)]),
    ]
    var body: some View {
        let colors = Self.choices.first { $0.0 == model.backdrop }?.2 ?? Self.choices[0].2
        LinearGradient(colors: colors, startPoint: .top, endPoint: .bottom).ignoresSafeArea()
    }
}

/// A picture from the server, with a quiet placeholder while it loads.
struct Artwork: View {
    let url: URL?
    var radius: CGFloat = 12
    var body: some View {
        AsyncImage(url: url) { phase in
            if let image = phase.image {
                image.resizable().scaledToFill()
            } else {
                Rectangle().fill(.white.opacity(0.06))
            }
        }
        .clipShape(RoundedRectangle(cornerRadius: radius, style: .continuous))
    }
}

/// A film, show, album or artist: its picture and name.
struct Poster: View {
    let item: JSON
    var width: CGFloat = 150
    var square = false
    var body: some View {
        VStack(alignment: .leading, spacing: 4) {
            Artwork(url: item.image)
                .frame(width: width, height: square ? width : width * 1.5)
                .overlay(alignment: .bottom) {
                    let ud = item.o("userData")
                    if ud.i("positionMs") > 0, item.i("runtimeMs") > 0 {
                        GeometryReader { g in
                            Capsule().fill(Color.accentColor)
                                .frame(width: g.size.width * min(1, Double(ud.i("positionMs")) / Double(item.i("runtimeMs"))), height: 4)
                                .frame(maxHeight: .infinity, alignment: .bottom)
                        }.padding(6)
                    }
                }
            Text(item.s("type") == "episode" ? item.s("seriesName") : item.s("name"))
                .font(.callout).lineLimit(1).frame(width: width, alignment: .leading)
            Text(item.i("year") > 0 ? String(item.i("year")) : item.artistLine)
                .font(.caption).foregroundStyle(.secondary).lineLimit(1).frame(width: width, alignment: .leading)
        }
        .contentShape(Rectangle())
    }
}

/// A row of posters under a title, scrolled sideways.
struct PosterRow: View {
    let title: String
    let items: [JSON]
    var square = false
    let pick: (JSON) -> Void
    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            Text(title).font(.title3.bold())
            ScrollView(.horizontal, showsIndicators: false) {
                LazyHStack(alignment: .top, spacing: 14) {
                    ForEach(Array(items.enumerated()), id: \.offset) { _, item in
                        Button { pick(item) } label: { Poster(item: item, square: square) }.buttonStyle(.plain)
                    }
                }
            }
        }
    }
}

/// A pill to pick from a few choices.
struct Chip: View {
    let label: String
    var selected = false
    let action: () -> Void
    var body: some View {
        Button(action: action) {
            Text(label).font(.callout.weight(.semibold)).padding(.horizontal, 14).padding(.vertical, 7)
                .foregroundStyle(selected ? Color.black : Color.primary)
                .background(selected ? AnyShapeStyle(Color.white) : AnyShapeStyle(.white.opacity(0.08)), in: Capsule())
        }.buttonStyle(.plain)
    }
}

extension Color {
    /// The core's "#AARRGGBB" or "#RRGGBB".
    init(hex: String) {
        var s = hex.trimmingCharacters(in: CharacterSet(charactersIn: "#"))
        if s.count == 8 { s.removeFirst(2) }
        let v = UInt32(s, radix: 16) ?? 0x7B4397
        self.init(red: Double((v >> 16) & 0xFF) / 255, green: Double((v >> 8) & 0xFF) / 255, blue: Double(v & 0xFF) / 255)
    }
}
