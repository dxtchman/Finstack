import AppKit
import SwiftUI

// The Glass theme's material, after Apple's Liquid Glass, as the phone draws it (Glass.kt): floating glass over the
// page (the system's own glass on macOS 26, a frosted material before), glass cards lying on the page, and the
// brighter lens for the chosen thing; every kind with the same bright rim and sheen.

/// The Glass theme's colours and sizes (themes/glass.json).
enum G {
    static let text = Color(hex: "#F5F5F7")
    static let dim = Color(hex: "#A8ACB8")
    static let surface = Color(hex: "#1A1D27")
    static let surfaceHigh = Color(hex: "#262A36")
    static let accent = Color(hex: "#F5F5F7")
    static let onAccent = Color(hex: "#111111")
    static let error = Color(hex: "#FF6B6B")
    static let cardRadius: CGFloat = 22
    /// The floating mini player and tab bar: the same width and height.
    static let barHeight: CGFloat = 62
    static let barHeightCompact: CGFloat = 50
    static let barMaxWidth: CGFloat = 460
    /// Room a page leaves at its bottom for the tab bar, and more while the mini player shows.
    static let bottomRoom: CGFloat = 120
    static let miniRoom: CGFloat = 72
    /// Pressed controls give a little and spring back.
    static let press = Animation.spring(response: 0.28, dampingFraction: 0.55)
    static let hover = Animation.spring(response: 0.3, dampingFraction: 0.75)
}

// The phone's type scale (Material's), in the system font.
extension Font {
    static let pageTitle = Font.system(size: 32, weight: .bold)
    static let headlineSmall = Font.system(size: 24, weight: .bold)
    static let titleLarge = Font.system(size: 22, weight: .bold)
    static let titleMedium = Font.system(size: 16, weight: .semibold)
    static let titleSmall = Font.system(size: 14, weight: .medium)
    static let bodyLarge = Font.system(size: 16)
    static let bodyMedium = Font.system(size: 14)
    static let bodySmall = Font.system(size: 12)
    static let labelLarge = Font.system(size: 14, weight: .medium)
    static let labelMedium = Font.system(size: 12, weight: .medium)
    static let labelSmall = Font.system(size: 11, weight: .medium)
}

extension Color {
    /// "#RRGGBB" or the core's "#AARRGGBB".
    init(hex: String) {
        var s = hex.trimmingCharacters(in: CharacterSet(charactersIn: "#"))
        var alpha = 1.0
        if s.count == 8 {
            alpha = Double(UInt32(s.prefix(2), radix: 16) ?? 255) / 255
            s.removeFirst(2)
        }
        let v = UInt32(s, radix: 16) ?? 0x7B4397
        self.init(.sRGB, red: Double((v >> 16) & 0xFF) / 255, green: Double((v >> 8) & 0xFF) / 255,
                  blue: Double(v & 0xFF) / 255, opacity: alpha)
    }
}

/// The glass's edge, drawn over every kind inside its shape: a sheen lying on the top, and a 1 pt rim bright at the
/// top left (where the light falls) and on the far side, faint between.
struct GlassEdge<S: InsettableShape>: View {
    let shape: S
    var strength: Double = 1

    var body: some View {
        GeometryReader { g in
            let w = max(g.size.width, 1)
            let h = max(g.size.height, 1)
            let r = max(w, h) / 2
            let dx = 0.7071 * r / w
            let dy = 0.7071 * r / h
            ZStack {
                shape.fill(LinearGradient(stops: [
                    .init(color: .white.opacity(0.10 * strength), location: 0),
                    .init(color: .white.opacity(0.015 * strength), location: 0.45),
                    .init(color: .black.opacity(0.06 * strength), location: 1),
                ], startPoint: .top, endPoint: .bottom))
                shape.strokeBorder(LinearGradient(stops: [
                    .init(color: .white.opacity(0.60 * strength), location: 0),
                    .init(color: .white.opacity(0.10 * strength), location: 0.28),
                    .init(color: .white.opacity(0.06 * strength), location: 0.72),
                    .init(color: .white.opacity(0.30 * strength), location: 1),
                ], startPoint: UnitPoint(x: 0.5 - dx, y: 0.5 - dy), endPoint: UnitPoint(x: 0.5 + dx, y: 0.5 + dy)), lineWidth: 1)
            }
        }
        .allowsHitTesting(false)
    }
}

/// Floating glass: what's behind it, blurred, under a whisper of the surface colour, with the edge and a soft shadow.
struct FloatingGlass<S: InsettableShape>: ViewModifier {
    let shape: S
    var tint: Double = 0.18

    @ViewBuilder
    func body(content: Content) -> some View {
        #if compiler(>=6.2)
        if #available(macOS 26.0, *) {
            content
                .glassEffect(.regular.tint(G.surface.opacity(tint)), in: shape)
                .overlay(GlassEdge(shape: shape, strength: 1))
                .contentShape(shape)
        } else {
            frosted(content)
        }
        #else
        frosted(content)
        #endif
    }

    /// Before macOS 26: the system's thinnest frosted material, tinted, with the edge.
    private func frosted(_ content: Content) -> some View {
        content
            .background {
                ZStack {
                    shape.fill(.ultraThinMaterial)
                    shape.fill(G.surface.opacity(tint))
                }
            }
            .overlay(GlassEdge(shape: shape, strength: 1))
            .clipShape(shape)
            .contentShape(shape)
            .compositingGroup()
            .shadow(color: .black.opacity(0.45), radius: 14, x: 0, y: 6)
    }
}

extension View {
    /// Things floating over the page: the tab bar, the mini player, menus, the scrubber's bubble.
    func floatingGlass<S: InsettableShape>(_ shape: S, tint: Double = 0.18) -> some View {
        modifier(FloatingGlass(shape: shape, tint: tint))
    }

    /// Things lying on the page: chips, header buttons, the back button, cards. White at 7 % with the edge.
    func glassCard<S: InsettableShape>(_ shape: S, fill: Double = 0.07) -> some View {
        self.background(shape.fill(Color.white.opacity(fill)))
            .overlay(GlassEdge(shape: shape, strength: 0.8))
            .clipShape(shape)
            .contentShape(shape)
    }

    /// The chosen thing inside glass: brighter glass.
    func glassLens<S: InsettableShape>(_ shape: S) -> some View {
        self.background(shape.fill(Color.white.opacity(0.16)))
            .overlay(GlassEdge(shape: shape, strength: 1.2))
            .clipShape(shape)
            .contentShape(shape)
    }

    /// A card brightens a little and grows to 1.05 under the pointer.
    func hoverLift(_ scale: CGFloat = 1.05) -> some View {
        modifier(HoverLift(scale: scale))
    }

    /// A control brightens a little under the pointer.
    func hoverGlow() -> some View {
        modifier(HoverGlow())
    }
}

struct HoverLift: ViewModifier {
    var scale: CGFloat
    @State private var on = false

    func body(content: Content) -> some View {
        content
            .scaleEffect(on ? scale : 1)
            .brightness(on ? 0.05 : 0)
            .animation(G.hover, value: on)
            .onHover { on = $0 }
    }
}

struct HoverGlow: ViewModifier {
    @State private var on = false

    func body(content: Content) -> some View {
        content
            .brightness(on ? 0.08 : 0)
            .animation(.easeOut(duration: 0.15), value: on)
            .onHover { on = $0 }
    }
}

/// Pressed, a control gives a little and springs back, as Liquid Glass does.
struct PressStyle: ButtonStyle {
    var scale: CGFloat = 0.93

    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .contentShape(Rectangle())
            .scaleEffect(configuration.isPressed ? scale : 1)
            .animation(G.press, value: configuration.isPressed)
    }
}

/// The backdrop choices; Jellyfin's purple and blue is the default. Remembered on this Mac.
enum Backdrops {
    static let all: [(id: String, name: String)] = [
        ("jellyfin", "Jellyfin"), ("midnight", "Midnight"), ("aurora", "Aurora"), ("sunset", "Sunset"),
        ("ocean", "Ocean"), ("nowplaying", "Now playing"),
    ]

    /// Top, bottom and the two glows of each (the glows nil for Midnight).
    static func colors(_ id: String) -> (top: Color, bottom: Color, glow1: Color?, glow2: Color?) {
        switch id {
        case "midnight": return (Color(hex: "#050505"), Color(hex: "#020202"), nil, nil)
        case "aurora": return (Color(hex: "#06231F"), Color(hex: "#040B0E"), Color(hex: "#2EE6A8"), Color(hex: "#3A7BFF"))
        case "sunset": return (Color(hex: "#2A0C1E"), Color(hex: "#0C0608"), Color(hex: "#FF5F8F"), Color(hex: "#FFA14A"))
        case "ocean": return (Color(hex: "#071A33"), Color(hex: "#03070F"), Color(hex: "#2F8BFF"), Color(hex: "#00D2E0"))
        default: return (Color(hex: "#1A0F2E"), Color(hex: "#07101E"), Color(hex: "#AA5CC3"), Color(hex: "#00A4DC"))
        }
    }
}

/// The backdrop under everything, drawn once: near black with a quiet wash of colour from the top left and the
/// bottom right; or (Now playing) the playing song's cover, blurred and dimmed.
struct GlassBackdrop: View {
    let choice: String
    var cover: URL?

    var body: some View {
        GeometryReader { g in
            ZStack {
                Color(hex: "#06060B")
                if choice == "nowplaying", let cover {
                    CoverWash(url: cover, size: g.size, scale: 1.6, blur: 80)
                    LinearGradient(colors: [.black.opacity(0.45), .black.opacity(0.75)], startPoint: .top, endPoint: .bottom)
                } else {
                    Wash(choice: choice == "nowplaying" ? "jellyfin" : choice, width: g.size.width)
                }
            }
            .frame(width: g.size.width, height: g.size.height)
        }
        .ignoresSafeArea()
    }
}

/// One of the colour backdrops.
struct Wash: View {
    let choice: String
    let width: CGFloat

    var body: some View {
        let c = Backdrops.colors(choice)
        ZStack {
            LinearGradient(colors: [c.top, Color(hex: "#0A0812"), Color(hex: "#06060B"), c.bottom], startPoint: .top, endPoint: .bottom)
            if let glow = c.glow1 {
                RadialGradient(colors: [glow.opacity(0.16), glow.opacity(0)], center: UnitPoint(x: 0.15, y: -0.02),
                               startRadius: 0, endRadius: max(width, 1) * 1.1)
            }
            if let glow = c.glow2 {
                RadialGradient(colors: [glow.opacity(0.12), glow.opacity(0)], center: UnitPoint(x: 0.9, y: 1.02),
                               startRadius: 0, endRadius: max(width, 1) * 1.1)
            }
        }
    }
}

/// A cover filling the space, scaled up and blurred (the Now playing backdrop and the player's background).
struct CoverWash: View {
    let url: URL
    let size: CGSize
    var scale: CGFloat = 1.6
    var blur: CGFloat = 80

    var body: some View {
        RemoteImage(url: url, placeholder: nil)
            .frame(width: size.width, height: size.height)
            .scaleEffect(scale)
            .blur(radius: blur)
            .clipped()
            .allowsHitTesting(false)
    }
}

/// A slider: a thin glass track with a bright fill and a round glass knob that grows while held.
struct GlassSlider: View {
    let value: Double
    var range: ClosedRange<Double> = 0...1
    var step: Double = 0
    var accent: Color = G.accent
    /// While dragging.
    var onChange: (Double) -> Void = { _ in }
    /// When let go.
    let onCommit: (Double) -> Void

    @State private var held = false
    @State private var hovering = false

    var body: some View {
        GeometryReader { g in
            let w = max(g.size.width, 27)
            let f = fraction
            ZStack(alignment: .leading) {
                Capsule().fill(Color.white.opacity(0.10))
                    .overlay(GlassEdge(shape: Capsule(), strength: 0.7))
                    .frame(height: 7)
                Capsule().fill(LinearGradient(colors: [accent.opacity(0.55), accent.opacity(0.95)], startPoint: .leading, endPoint: .trailing))
                    .frame(width: 13 + (w - 26) * f, height: 7)
                Circle()
                    .fill(LinearGradient(colors: [.white, Color(hex: "#E6E8EE")], startPoint: .top, endPoint: .bottom))
                    .overlay(GlassEdge(shape: Circle(), strength: 1.4))
                    .frame(width: 26, height: 26)
                    .shadow(color: .black.opacity(0.5), radius: 5, x: 0, y: 2)
                    .scaleEffect(held ? 1.18 : hovering ? 1.06 : 1)
                    .animation(G.press, value: held)
                    .animation(G.hover, value: hovering)
                    .offset(x: (w - 26) * f)
            }
            .frame(width: w, height: g.size.height)
            .contentShape(Rectangle())
            .onHover { hovering = $0 }
            .gesture(DragGesture(minimumDistance: 0)
                .onChanged { v in
                    held = true
                    onChange(at(v.location.x, w))
                }
                .onEnded { v in
                    held = false
                    onCommit(at(v.location.x, w))
                })
        }
        .frame(height: 30)
    }

    private var fraction: Double {
        let span = range.upperBound - range.lowerBound
        guard span > 0 else { return 0 }
        return min(1, max(0, (value - range.lowerBound) / span))
    }

    private func at(_ x: CGFloat, _ w: CGFloat) -> Double {
        let f = min(1, max(0, Double((x - 13) / (w - 26))))
        var v = range.lowerBound + f * (range.upperBound - range.lowerBound)
        if step > 0 { v = (v / step).rounded() * step }
        return min(range.upperBound, max(range.lowerBound, v))
    }
}

/// A switch in the Glass theme's colours: white when on.
struct GlassToggle: View {
    let on: Bool
    let change: (Bool) -> Void

    var body: some View {
        Button { change(!on) } label: {
            ZStack(alignment: on ? .trailing : .leading) {
                Capsule().fill(on ? G.accent : Color.white.opacity(0.12))
                    .overlay(GlassEdge(shape: Capsule(), strength: on ? 0.4 : 0.8))
                Circle().fill(on ? G.onAccent : G.dim)
                    .frame(width: on ? 20 : 16, height: on ? 20 : 16)
                    .padding(on ? 4 : 6)
            }
            .frame(width: 48, height: 28)
            .animation(G.press, value: on)
        }
        .buttonStyle(PressStyle())
    }
}
