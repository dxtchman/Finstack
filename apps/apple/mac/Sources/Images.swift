import AppKit
import ImageIO
import SwiftUI

/// Pictures from the servers, kept in memory while they're used and on disk for next time (the core's image
/// addresses carry the picture's tag and size, so a kept one never goes stale).
final class ImageStore: @unchecked Sendable {
    static let shared = ImageStore()
    private let memory = NSCache<NSURL, NSImage>()
    private let session: URLSession

    private init() {
        memory.countLimit = 1500
        memory.totalCostLimit = 320 << 20
        let config = URLSessionConfiguration.default
        let dir = FileManager.default.urls(for: .cachesDirectory, in: .userDomainMask)[0].appendingPathComponent("Finstack/Images")
        config.urlCache = URLCache(memoryCapacity: 32 << 20, diskCapacity: 768 << 20, directory: dir)
        config.requestCachePolicy = .returnCacheDataElseLoad
        config.httpMaximumConnectionsPerHost = 6
        session = URLSession(configuration: config)
    }

    func cached(_ url: URL) -> NSImage? {
        memory.object(forKey: url as NSURL)
    }

    func load(_ url: URL) async -> NSImage? {
        if let image = cached(url) { return image }
        guard let (data, response) = try? await session.data(from: url),
              (response as? HTTPURLResponse)?.statusCode ?? 200 < 400 else { return nil }
        // Decoded here, off the main thread, so scrolling never waits for a picture to unpack.
        let image: NSImage
        var cost = data.count
        if let source = CGImageSourceCreateWithData(data as CFData, nil),
           let cg = CGImageSourceCreateImageAtIndex(source, 0, [kCGImageSourceShouldCacheImmediately: true] as CFDictionary) {
            image = NSImage(cgImage: cg, size: NSSize(width: cg.width, height: cg.height))
            cost = cg.bytesPerRow * cg.height
        } else if let decoded = NSImage(data: data) {
            image = decoded
        } else {
            return nil
        }
        memory.setObject(image, forKey: url as NSURL, cost: cost)
        return image
    }
}

/// A picture from a server, filling its frame (cropped), with a quiet placeholder (an icon on the raised surface)
/// while it loads or when there's none. It fades in.
struct RemoteImage: View {
    let url: URL?
    /// The SF Symbol shown while there's no picture; nil for no placeholder at all.
    var placeholder: String? = "photo"
    var fit = false
    @State private var image: NSImage?
    @State private var shownFor: URL?

    var body: some View {
        Color.clear
            .overlay {
                ZStack {
                    if let placeholder, image == nil {
                        G.surfaceHigh
                        GeometryReader { g in
                            Image(systemName: placeholder)
                                .font(.system(size: max(12, min(g.size.width, g.size.height) * 0.3)))
                                .foregroundStyle(G.dim.opacity(0.8))
                                .frame(width: g.size.width, height: g.size.height)
                        }
                    }
                    if let image {
                        Image(nsImage: image)
                            .resizable()
                            .interpolation(.high)
                            .aspectRatio(contentMode: fit ? .fit : .fill)
                            .transition(.opacity)
                    }
                }
            }
            .clipped()
            .task(id: url) { await load() }
    }

    private func load() async {
        guard let url else {
            image = nil
            return
        }
        if shownFor == url, image != nil { return }
        if let kept = ImageStore.shared.cached(url) {
            image = kept
            shownFor = url
            return
        }
        if shownFor != url { image = nil }
        let loaded = await ImageStore.shared.load(url)
        guard !Task.isCancelled else { return }
        withAnimation(.easeOut(duration: 0.25)) {
            image = loaded
            shownFor = url
        }
    }
}

/// A title's logo, as large as fits its box, else the name in bold.
struct LogoImage: View {
    let url: URL?
    let name: String
    var height: CGFloat = 58
    var maxWidth: CGFloat = 360
    var font: Font = .headlineSmall
    @State private var image: NSImage?
    @State private var failed = false

    var body: some View {
        Group {
            if let image {
                Image(nsImage: image)
                    .resizable()
                    .interpolation(.high)
                    .aspectRatio(contentMode: .fit)
                    .frame(maxWidth: maxWidth, maxHeight: height, alignment: .bottomLeading)
            } else if url == nil || failed {
                Text(name).font(font).foregroundStyle(.white).lineLimit(2)
            } else {
                Color.clear.frame(width: 1, height: height)
            }
        }
        .task(id: url) {
            guard let url else { return }
            image = ImageStore.shared.cached(url)
            if image == nil {
                let loaded = await ImageStore.shared.load(url)
                image = loaded
                failed = loaded == nil
            }
        }
    }
}

/// A cover's colours, picked by the core from a 32 × 32 copy of it (music.palette): two or three, the main first.
@MainActor
enum CoverPalette {
    private static var kept: [URL: [Color]] = [:]
    private static var keptSong: [URL: [RGB]] = [:]

    static func colors(_ url: URL?) async -> [Color] {
        guard let url else { return [] }
        if let c = kept[url] { return c }
        guard let image = await ImageStore.shared.load(url), let pixels = pixels(image) else { return [] }
        let r = try? await Core.shared.obj("music.palette", ["pixels": pixels])
        let colors = (r?["colors"] as? [String] ?? []).map { Color(hex: $0) }
        if kept.count > 60 {
            kept.removeAll()
            keptSong.removeAll()
        }
        kept[url] = colors
        keptSong[url] = (r?["song"] as? [String] ?? []).compactMap { RGB(hex: $0) }
        return colors
    }

    /// The song's three colours for the waveform and the rings (music.palette "song"), once colors() has them.
    static func song(_ url: URL?) -> [RGB] { url.flatMap { keptSong[$0] } ?? [] }

    /// The picture shrunk to 32 × 32, as 0xAARRGGBB numbers.
    private static func pixels(_ image: NSImage) -> [UInt32]? {
        guard let cg = image.cgImage(forProposedRect: nil, context: nil, hints: nil) else { return nil }
        let side = 32
        var data = [UInt8](repeating: 0, count: side * side * 4)
        let drawn: Bool = data.withUnsafeMutableBytes { raw -> Bool in
            guard let ctx = CGContext(data: raw.baseAddress, width: side, height: side, bitsPerComponent: 8, bytesPerRow: side * 4,
                                      space: CGColorSpaceCreateDeviceRGB(),
                                      bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else { return false }
            ctx.interpolationQuality = .medium
            ctx.draw(cg, in: CGRect(x: 0, y: 0, width: side, height: side))
            return true
        }
        guard drawn else { return nil }
        var out: [UInt32] = []
        out.reserveCapacity(side * side)
        for i in 0..<(side * side) {
            let r = UInt32(data[i * 4]), g = UInt32(data[i * 4 + 1]), b = UInt32(data[i * 4 + 2]), a = UInt32(data[i * 4 + 3])
            out.append((a << 24) | (r << 16) | (g << 8) | b)
        }
        return out
    }
}
