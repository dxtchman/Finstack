import AppKit
import IOKit.pwr_mgt
import SwiftUI

// Now playing's moving parts, as Sonicwave draws them: the spinning record and its ring of bars, the square cover's
// border of bars, the swirling waves round the play button, and the waveform that moves with the music. The music
// itself is read by the core (music.viz); these only draw it.

/// A colour as red, green and blue (0–1), to mix and fade while drawing.
struct RGB: Equatable {
    var r: Double
    var g: Double
    var b: Double

    init(r: Double, g: Double, b: Double) {
        self.r = r
        self.g = g
        self.b = b
    }

    /// "#rrggbb".
    init?(hex: String) {
        let h = hex.hasPrefix("#") ? String(hex.dropFirst()) : hex
        guard h.count == 6, let v = UInt32(h, radix: 16) else { return nil }
        self.init(r: Double((v >> 16) & 0xff) / 255, g: Double((v >> 8) & 0xff) / 255, b: Double(v & 0xff) / 255)
    }

    init(_ color: Color) {
        let c = NSColor(color).usingColorSpace(.sRGB) ?? NSColor.white
        self.init(r: Double(c.redComponent), g: Double(c.greenComponent), b: Double(c.blueComponent))
    }

    static let white = RGB(r: 1, g: 1, b: 1)

    func color(_ alpha: Double = 1) -> Color { Color(.sRGB, red: r, green: g, blue: b, opacity: max(0, min(1, alpha))) }
    func mix(_ o: RGB, _ t: Double) -> RGB { RGB(r: r + (o.r - r) * t, g: g + (o.g - g) * t, b: b + (o.b - b) * t) }
}

/// A colour part way along [stops] (0 = the first, 1 = the last).
func along(_ stops: [RGB], _ f: Double) -> RGB {
    guard stops.count > 1 else { return stops.first ?? .white }
    let x = max(0, min(1, f)) * Double(stops.count - 1)
    let i = min(stops.count - 2, Int(x))
    return stops[i].mix(stops[i + 1], x - Double(i))
}

/// [stops] there and back, for things that go all the way round (a ring).
func loopOf(_ stops: [RGB]) -> [RGB] {
    stops.count == 1 ? [stops[0], stops[0]] : stops + stops.dropLast().reversed()
}

/// The music, read once for everything on Now playing that moves with it (music.viz, about 30 times a second while
/// it plays, then until everything has settled).
@MainActor
final class LiveViz: ObservableObject {
    static let bands = 24
    @Published var levels: [Double] = Array(repeating: 0, count: 24)
    @Published var bass: Double = 0
    @Published var blend: JSON?
    private var task: Task<Void, Never>?

    func run(playing: Bool) {
        task?.cancel()
        task = Task { [weak self] in
            while !Task.isCancelled {
                guard let r = try? await Core.shared.obj("music.viz") else { break }
                guard let self, !Task.isCancelled else { break }
                let l = (r["levels"] as? [NSNumber] ?? []).map { $0.doubleValue }
                self.levels = l.count == LiveViz.bands ? l : Array(repeating: 0, count: LiveViz.bands)
                self.bass = r.d("bass")
                self.blend = r["blend"] as? JSON
                if !playing && r.b("still") && self.blend == nil { break }
                try? await Task.sleep(nanoseconds: 33_000_000)
            }
        }
    }

    func stop() { task?.cancel() }
}

/// While Now playing shows and music plays (Settings: Keep the screen on), the Mac doesn't sleep or dim the screen.
enum ScreenAwake {
    private static var assertion: IOPMAssertionID = 0
    private static var held = false

    static func set(_ on: Bool) {
        if on == held { return }
        if on {
            var id: IOPMAssertionID = 0
            let ok = IOPMAssertionCreateWithName(kIOPMAssertionTypePreventUserIdleDisplaySleep as CFString,
                                                 IOPMAssertionLevel(kIOPMAssertionLevelOn),
                                                 "Now playing is open and music is playing" as CFString, &id)
            if ok == kIOReturnSuccess {
                assertion = id
                held = true
            }
        } else {
            IOPMAssertionRelease(assertion)
            held = false
        }
    }
}

// ---------------------------------------------------------------- the record

/// A turning angle that spins up and coasts down like something with weight: 45° a second (8 s a turn) while playing,
/// easing to a stop when paused.
@MainActor
final class DiscSpin: ObservableObject {
    private(set) var angle: Double = 0
    private var vel: Double = 0
    private var last: Date?
    /// At rest (paused and stopped turning): nothing to animate.
    @Published private(set) var resting = true

    func advance(to now: Date, target: Double) -> Double {
        if let last {
            let dt = min(0.05, now.timeIntervalSince(last))
            vel += (target - vel) * min(1, dt * 1.8)
            angle = (angle + vel * dt).truncatingRemainder(dividingBy: 360)
        }
        last = now
        let still = target == 0 && abs(vel) < 0.3
        if still { vel = 0 }
        if still != resting { DispatchQueue.main.async { self.resting = still } }
        return angle
    }

    func wake() {
        last = nil
        if resting { resting = false }
    }
}

/// The song as a spinning picture disc (Sonicwave's): its cover printed on a record, with fine grooves, a label ring
/// and the spindle hole, turning while the song plays and coasting to a stop on pause. The light on it doesn't turn,
/// so it reads as a real, shiny disc.
struct SpinningDisc: View {
    let url: URL?
    let playing: Bool
    var speed: Double = 1
    @StateObject private var spin = DiscSpin()

    var body: some View {
        let target = playing ? 45 * max(0.5, min(2, speed)) : 0
        ZStack {
            TimelineView(.animation(minimumInterval: nil, paused: !playing && spin.resting)) { tl in
                // A touch larger than the disc, so covers with a thin white frame don't show it as a square edge.
                RemoteImage(url: url, placeholder: "music.note")
                    .scaleEffect(1.1)
                    .rotationEffect(.degrees(spin.advance(to: tl.date, target: target)))
            }
            DiscOverlay()
        }
        .clipShape(Circle())
        .onChange(of: playing) { _, on in if on { spin.wake() } }
    }
}

/// The grooves, the rim and label ring, the spindle hole and the light: they don't turn.
struct DiscOverlay: View {
    var body: some View {
        Canvas { ctx, size in
            let r = min(size.width, size.height) / 2
            let c = CGPoint(x: size.width / 2, y: size.height / 2)
            func circle(_ rr: CGFloat) -> Path { Path(ellipseIn: CGRect(x: c.x - rr, y: c.y - rr, width: rr * 2, height: rr * 2)) }
            // Grooves: very fine rings over the picture, a little stronger every so often like the tracks of a record.
            var rr = r * 0.985
            var k = 0
            while rr > r * 0.30 {
                ctx.stroke(circle(rr), with: .color(.black.opacity(k % 11 == 0 ? 0.16 : 0.05)), lineWidth: 1.2)
                rr -= max(r * 0.012, 2.2)
                k += 1
            }
            // The rim and the label ring round the middle.
            ctx.stroke(circle(r * 0.995), with: .color(.black.opacity(0.55)), lineWidth: r * 0.02)
            ctx.stroke(circle(r * 0.30), with: .color(.black.opacity(0.22)), lineWidth: r * 0.012)
            ctx.fill(circle(r * 0.155), with: .color(.white.opacity(0.10)))
            ctx.stroke(circle(r * 0.155), with: .color(.black.opacity(0.35)), lineWidth: r * 0.008)
            // The spindle hole.
            ctx.fill(circle(r * 0.045), with: .color(Color(hex: "#0B0B0D")))
            ctx.stroke(circle(r * 0.045), with: .color(.white.opacity(0.18)), lineWidth: r * 0.006)
            // Light falling on it from above (it doesn't turn with the disc).
            let light = Gradient(stops: [
                .init(color: .clear, location: 0), .init(color: .white.opacity(0.13), location: 0.10), .init(color: .clear, location: 0.20),
                .init(color: .clear, location: 0.60), .init(color: .white.opacity(0.10), location: 0.70), .init(color: .clear, location: 0.80),
                .init(color: .clear, location: 1),
            ])
            ctx.fill(circle(r), with: .conicGradient(light, center: c, angle: .zero))
            ctx.fill(circle(r), with: .radialGradient(Gradient(colors: [.clear, .black.opacity(0.18)]), center: c, startRadius: 0, endRadius: r))
        }
        .allowsHitTesting(false)
    }
}

/// Sonicwave's cover visualizer: bars all the way round the record (round) or the square cover, pushing out from
/// behind it with the music, and a glow in the song's colours that swells on the beat. side: the cover's size, centred.
struct VizRing: View {
    @ObservedObject var viz: LiveViz
    let side: CGFloat
    let round: Bool
    var corner: CGFloat = 18
    let palette: [RGB]

    var body: some View {
        let levels = viz.levels
        let bass = viz.bass
        Canvas { ctx, size in
            guard side > 20, !palette.isEmpty else { return }
            let loop = loopOf(palette)
            let c = CGPoint(x: size.width / 2, y: size.height / 2)
            let bands = LiveViz.bands
            func level(_ band: Int) -> Double { min(1, (max(0, levels[max(0, min(bands - 1, band))])).squareRoot()) }
            // The glow, the song's colours running round it, swelling with the bass.
            let glow = 2 + 9 * bass
            let sweep = Gradient(colors: (loop + loop.dropFirst()).map { $0.color() })
            var g = ctx
            g.opacity = 0.12 + 0.40 * bass
            let ringPath: Path
            if round {
                let rr = side / 2 + glow / 2
                ringPath = Path(ellipseIn: CGRect(x: c.x - rr, y: c.y - rr, width: rr * 2, height: rr * 2))
            } else {
                let w = side + glow
                ringPath = Path(roundedRect: CGRect(x: c.x - w / 2, y: c.y - w / 2, width: w, height: w), cornerRadius: corner + glow / 2)
            }
            g.stroke(ringPath, with: .conicGradient(sweep, center: c, angle: .zero), lineWidth: glow)
            // Each bar starts under the cover (drawn over them), so it pushes out from behind it.
            let under: CGFloat = 8, gap: CGFloat = 2, maxLen: CGFloat = 15
            func bar(_ from: CGPoint, _ to: CGPoint, _ col: RGB, _ lv: Double, _ stroke: CGFloat) {
                var p = Path()
                p.move(to: from)
                p.addLine(to: to)
                if lv > 0.55 {
                    ctx.stroke(p, with: .color(col.color(0.22 * lv)), style: StrokeStyle(lineWidth: stroke * 2.4, lineCap: .round))
                }
                ctx.stroke(p, with: .color(col.mix(.white, 0.25 * lv).color(0.45 + 0.55 * lv)), style: StrokeStyle(lineWidth: stroke, lineCap: .round))
            }
            if round {
                let r = side / 2
                let total = 96
                let stroke = (2 * .pi * r / CGFloat(total)) * 0.5
                for k in 0..<total {
                    let a = Double(k) / Double(total) * 2 * .pi - .pi / 2
                    // The spectrum mirrored all the way round so it joins up at the top; quiet parts lifted.
                    let m = k * bands * 2 / total
                    let lv = level(m < bands ? m : 2 * bands - 1 - m)
                    let out = gap + 1.5 + maxLen * CGFloat(lv)
                    let dx = CGFloat(cos(a)), dy = CGFloat(sin(a))
                    // Round the ring through the song's colours and back, twice.
                    let col = along(loop, (Double(k) * 2 / Double(total)).truncatingRemainder(dividingBy: 1))
                    bar(CGPoint(x: c.x + dx * (r - under), y: c.y + dy * (r - under)),
                        CGPoint(x: c.x + dx * (r + out), y: c.y + dy * (r + out)), col, lv, stroke)
                }
            } else {
                let left = c.x - side / 2, top = c.y - side / 2
                let inset = max(corner, 18)
                let per = 18
                let total = per * 4
                let stroke = (side - 2 * inset) / CGFloat(per) * 0.5
                for k in 0..<total {
                    let edge = k / per
                    let at = inset + (CGFloat(k % per) + 0.5) / CGFloat(per) * (side - 2 * inset)
                    let m = k * bands * 2 / total
                    let lv = level(m < bands ? m : 2 * bands - 1 - m)
                    let out = gap + 1.5 + maxLen * CGFloat(lv)
                    let from: CGPoint, to: CGPoint
                    switch edge {
                    case 0: from = CGPoint(x: left + at, y: top + under); to = CGPoint(x: left + at, y: top - out)
                    case 1: from = CGPoint(x: left + side - under, y: top + at); to = CGPoint(x: left + side + out, y: top + at)
                    case 2: from = CGPoint(x: left + side - at, y: top + side - under); to = CGPoint(x: left + side - at, y: top + side + out)
                    default: from = CGPoint(x: left + under, y: top + side - at); to = CGPoint(x: left - out, y: top + side - at)
                    }
                    bar(from, to, along(loop, (Double(k) + 0.5) / Double(total)), lv, stroke)
                }
            }
        }
        .allowsHitTesting(false)
    }
}

/// Sonicwave's waves round the play button: a solid circle right against it, its outer edge swirling and breathing
/// with the music (the bass swells it, the mids and highs ripple it), in the song's colours.
struct PlayRing: View {
    @ObservedObject var viz: LiveViz
    let button: CGFloat
    let palette: [RGB]

    var body: some View {
        let lv = viz.levels
        let low = viz.bass
        Canvas { ctx, size in
            guard !palette.isEmpty, lv.count >= 19 else { return }
            let t = Date().timeIntervalSince1970.truncatingRemainder(dividingBy: 1000)
            let mid = (lv[4] + lv[5] + lv[6] + lv[7] + lv[8]) / 5
            let high = (lv[12] + lv[14] + lv[16] + lv[18]) / 4
            let c = CGPoint(x: size.width / 2, y: size.height / 2)
            let base = button / 2 * CGFloat(1 + 0.05 * low)
            let sweep = GraphicsContext.Shading.conicGradient(Gradient(colors: loopOf(palette).map { $0.color() }), center: c, angle: .zero)
            func blob(_ extra: CGFloat, _ depth: CGFloat, _ phase: Double) -> Path {
                var p = Path()
                let n = 120
                for i in 0...n {
                    let a = Double(i) * 2 * .pi / Double(n)
                    let w = 0.55 * sin(3 * a + t * 1.3 + phase) * (0.35 + low) +
                        0.30 * sin(5 * a - t * 1.9 + phase * 1.7) * (0.25 + mid) +
                        0.15 * sin(8 * a + t * 2.6) * high
                    // Only outwards: the edge never comes in closer than the circle round the button.
                    let r = base + extra + depth * CGFloat(0.5 + 0.5 * max(-1, min(1, w)))
                    let pt = CGPoint(x: c.x + CGFloat(cos(a)) * r, y: c.y + CGFloat(sin(a)) * r)
                    if i == 0 { p.move(to: pt) } else { p.addLine(to: pt) }
                }
                p.closeSubpath()
                return p
            }
            var g = ctx
            g.opacity = 0.16 + 0.24 * mid
            g.fill(blob(1.5, 6 * CGFloat(0.5 + 0.5 * mid + 0.3 * low), 2.1), with: sweep)
            g.opacity = 0.34 + 0.36 * low
            g.fill(blob(1, 3.5 * CGFloat(0.5 + 0.6 * low), 0), with: sweep)
            g.opacity = 0.75
            let rr = base + 1
            g.stroke(Path(ellipseIn: CGRect(x: c.x - rr, y: c.y - rr, width: rr * 2, height: rr * 2)), with: sweep, lineWidth: 2)
        }
        .allowsHitTesting(false)
    }
}

// ---------------------------------------------------------------- the waveform

/// What the waveform says during a blend: "Automix • Bass swap", or "Crossfade" when the beats weren't matched.
func blendLabel(_ blend: JSON) -> String {
    if blend["beatMatched"] != nil && !blend.b("beatMatched") { return "Crossfade" }
    switch blend.s("style") {
    case "bassswap": return "Automix • Bass swap"
    case "filter": return "Automix • Filter sweep"
    case "echo": return "Automix • Echo out"
    default: return "Automix • Smooth blend"
    }
}

/// The seek bar drawn as the song's waveform (bars already shaped by the core: music.waveform "shaped"). Played bars
/// sweep through the song's colours along the bar, what's still to come is grey. While playing, the bars ripple
/// gently and the ones around the playhead pulse with the music (bass in the middle, highs toward the edges) with a
/// soft glow. During a blend, the old song's waveform (from) slides away to the left as the new one comes in from the
/// right (morph 0 to 1). While you drag (played: where the song really is), the stretch between there and your finger
/// turns white, with a line at your finger.
struct WaveBar: View {
    @ObservedObject var viz: LiveViz
    let wave: [Double]
    let progress: Double
    let played: Double?
    let moving: Bool
    var from: [Double]?
    var morph: Double = 1
    let palette: [RGB]
    let onChange: (Double) -> Void
    let onDone: () -> Void

    var body: some View {
        let levels = viz.levels
        let bass = viz.bass
        GeometryReader { geo in
            Canvas { ctx, size in
                draw(ctx, size, levels, bass)
            }
            .contentShape(Rectangle())
            .gesture(DragGesture(minimumDistance: 0)
                .onChanged { v in onChange(max(0, min(1, v.location.x / max(1, geo.size.width)))) }
                .onEnded { _ in onDone() })
        }
        .frame(height: 48)
    }

    private func draw(_ base: GraphicsContext, _ size: CGSize, _ levels: [Double], _ bass: Double) {
        guard !wave.isEmpty, size.width > 10, !palette.isEmpty else { return }
        let t = Date().timeIntervalSince1970.truncatingRemainder(dividingBy: 1000)
        let mid = size.height / 2
        let bands = LiveViz.bands
        let c2 = palette.last ?? .white
        let playedShading = GraphicsContext.Shading.linearGradient(Gradient(colors: (palette.count == 1 ? [palette[0], palette[0]] : palette).map { $0.color() }),
                                                                     startPoint: .zero, endPoint: CGPoint(x: size.width, y: 0))
        // Blend: the old waveform moves out to the left while the new one slides in behind it.
        let p = from != nil && morph < 1 ? morph * morph * (3 - 2 * morph) : 1
        base.drawLayer { layer in
            // A copy draws into the same layer (the nested functions can't hold on to the layer itself).
            let ctx = layer
            func line(_ x: CGFloat, _ top: CGFloat, _ bottom: CGFloat, _ w: CGFloat, _ shading: GraphicsContext.Shading, _ alpha: Double) {
                var g = ctx
                g.opacity = max(0, min(1, alpha))
                var path = Path()
                path.move(to: CGPoint(x: x, y: top))
                path.addLine(to: CGPoint(x: x, y: bottom))
                g.stroke(path, with: shading, style: StrokeStyle(lineWidth: w, lineCap: .round))
            }
            func drawWave(_ arr: [Double], _ shiftX: CGFloat, _ fade: Double, _ isNew: Bool, _ headFrac: Double) {
                let n = arr.count
                guard n > 0 else { return }
                let w = size.width / CGFloat(n)
                let head = Int(headFrac * Double(n))
                let zone = max(8, Int(Double(n) * 0.22))
                let headX = shiftX + CGFloat(headFrac) * size.width
                // Bars stay under 82% of the height, so the playhead line is always the tallest thing here.
                let maxH = size.height * 0.82
                // Past the playhead, the colour fades into grey over a short stretch.
                let fadeW = size.width * 0.06
                for i in 0..<n {
                    let x = shiftX + CGFloat(i) * w + w / 2
                    if x < -w || x > size.width + w { continue }
                    let f = (Double(i) + 0.5) / Double(n)
                    var h = arr[i] * Double(size.height)
                    var glow = 0.0
                    if moving {
                        // A wave travelling along the bars, every bar breathing with the bass…
                        h *= 1 + 0.09 * sin(Double(i) * 0.33 - t * 3.6) + 0.16 * bass
                        // …and the bars around the playhead jumping with the music.
                        if played == nil {
                            let d = abs(i - head)
                            if d < zone {
                                let near = 1 - Double(d) / Double(zone)
                                let lv = levels[max(0, min(bands - 1, d * bands / zone))] * near
                                h *= 1 + 2.2 * lv
                                glow = lv
                            }
                        }
                    }
                    let lift = played != nil ? 1 + 0.35 * max(0, min(1, 1 - abs(f - progress) * Double(n) / 3)) : 1
                    let hh = max(w * 0.6, min(maxH, CGFloat(h * lift)))
                    let top = mid - hh / 2, bottom = mid + hh / 2
                    // A bar counts as played once the playhead reaches its left edge, so the colour meets the line.
                    let isPlayed = isNew ? (x - w / 2) <= headX : true
                    let col = along(palette, Double(x / size.width))
                    let rest = RGB.white.mix(col, 0.3)
                    if glow > 0.12 && isPlayed && isNew { line(x, top, bottom, w * 1.8, .color(col.color()), min(0.25, 0.3 * glow * fade)) }
                    if !isNew {
                        line(x, top, bottom, w * 0.62, .color(c2.color()), 0.55 * fade)
                    } else if let played, f > min(played, progress) && f <= max(played, progress) {
                        line(x, top, bottom, w * 0.62, .color(.white), fade)
                    } else if isPlayed {
                        line(x, top, bottom, w * 0.62, playedShading, fade)
                    } else if played == nil && x - headX < fadeW {
                        let k = max(0, min(1, Double((x - headX) / fadeW)))
                        line(x, top, bottom, w * 0.62, .color(col.mix(rest, k * k).color()), (0.85 + (0.24 - 0.85) * k * k) * fade)
                    } else {
                        line(x, top, bottom, w * 0.62, .color(rest.color()), 0.24 * fade)
                    }
                }
            }
            let newShift = p < 1 && from != nil ? CGFloat(1 - p) * size.width : 0
            if p < 1, let from {
                // The old song (near its end) slides off to the left as the new one comes in from the right.
                drawWave(from, -CGFloat(p) * size.width, 1 - p, false, 0.97)
                drawWave(wave, newShift, 0.35 + 0.65 * p, true, progress)
            } else {
                drawWave(wave, 0, 1, true, progress)
            }
            // A light sheen toward the tips of the bars (only over them).
            var sheen = ctx
            sheen.blendMode = .sourceAtop
            sheen.fill(Path(CGRect(origin: .zero, size: size)), with: .linearGradient(
                Gradient(stops: [.init(color: .white.opacity(0.40), location: 0), .init(color: .clear, location: 0.5),
                                 .init(color: .white.opacity(0.40), location: 1)]),
                startPoint: .zero, endPoint: CGPoint(x: 0, y: size.height)))
            if played != nil {
                let fx = CGFloat(progress) * size.width
                line(fx, 0, size.height, 2, .color(.white), 1)
            } else {
                // The playhead: a light line where the song is, taller than every bar, riding in with the new song.
                let fx = newShift + CGFloat(progress) * size.width
                line(fx, 1, size.height - 1, 2, .color(Color(hex: "#D9DBE3")), 0.85 + 0.15 * bass)
            }
        }
    }
}
