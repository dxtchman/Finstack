import AppKit

/// Films and shows play in their own window, drawn by the core's player (libmpv) into its view.
@MainActor
final class VideoWindow: NSObject, NSWindowDelegate {
    static let shared = VideoWindow()
    private var window: NSWindow?
    private var view: NSView?

    func show() {
        if window == nil {
            let w = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 1280, height: 720),
                             styleMask: [.titled, .closable, .resizable, .miniaturizable, .fullSizeContentView],
                             backing: .buffered, defer: false)
            w.title = "Finstack"
            w.titlebarAppearsTransparent = true
            w.backgroundColor = .black
            w.collectionBehavior = [.fullScreenPrimary]
            w.isReleasedWhenClosed = false
            let v = NSView(frame: w.contentLayoutRect)
            v.wantsLayer = true
            v.layer?.backgroundColor = NSColor.black.cgColor
            v.autoresizingMask = [.width, .height]
            w.contentView = v
            w.delegate = self
            w.center()
            window = w
            view = v
        }
        window?.makeKeyAndOrderFront(nil)
        Core.shared.setVideoView(view)
    }

    func close() {
        window?.close()
    }

    /// Whether a key press came in this window (Space and the arrows work the film there).
    func owns(_ w: NSWindow?) -> Bool {
        w != nil && w === window
    }

    nonisolated func windowWillClose(_ notification: Notification) {
        Task { @MainActor in
            Core.shared.setVideoView(nil)
            _ = try? await Core.shared.call("video.stop")
            AppModel.shared.afterVideo()
        }
    }

    nonisolated func windowDidResize(_ notification: Notification) {
        Task { @MainActor in
            if let view = self.view, self.window?.isVisible == true { Core.shared.setVideoView(view) }
        }
    }
}
