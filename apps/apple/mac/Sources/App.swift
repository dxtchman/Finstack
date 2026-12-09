import AppKit
import SwiftUI

/// Firefin for the Mac.
@main
struct FirefinApp: App {
    @NSApplicationDelegateAdaptor(AppDelegate.self) var delegate
    @StateObject private var model = AppModel.shared

    // Before the model and the core start: the old name's folder, settings and tokens come over (once).
    init() { OldName.moveOver() }

    var body: some Scene {
        WindowGroup("Firefin") {
            ContentView()
                .environmentObject(model)
                .preferredColorScheme(.dark)
                .tint(G.accent)
                .task { await model.start() }
        }
        .defaultSize(width: 1280, height: 820)
        .windowStyle(.hiddenTitleBar)
        .commands {
            // Settings live in the window, on the tab's own page (as the phone's gear by Refresh).
            CommandGroup(replacing: .appSettings) {
                Button("Settings…") { model.openSettings() }.keyboardShortcut(",", modifiers: .command)
            }
            CommandGroup(replacing: .newItem) {}
            CommandMenu("Go") {
                Button("Media") { model.choose(.media) }.keyboardShortcut("1", modifiers: .command)
                Button("Music") { model.choose(.music) }.keyboardShortcut("2", modifiers: .command)
                Button("Profile") { model.choose(.profile) }.keyboardShortcut("3", modifiers: .command)
                Divider()
                Button("Back") { model.back() }.keyboardShortcut("[", modifiers: .command).disabled(model.pages.isEmpty)
            }
            CommandMenu("Playback") {
                Button(model.playing ? "Pause" : "Play") { model.command("music.toggle") }.disabled(model.song == nil)
                Button("Next Song") { model.command("music.next") }.keyboardShortcut(.rightArrow, modifiers: .command)
                Button("Previous Song") { model.command("music.previous") }.keyboardShortcut(.leftArrow, modifiers: .command)
                Divider()
                Button("Now Playing") { model.open(.nowPlaying) }.keyboardShortcut("p", modifiers: [.command, .shift]).disabled(model.song == nil)
                Button("Queue") { model.open(.queue) }.keyboardShortcut("u", modifiers: [.command, .shift]).disabled(model.song == nil)
            }
        }
    }
}

final class AppDelegate: NSObject, NSApplicationDelegate {
    private var keys: Any?

    func applicationDidFinishLaunching(_ notification: Notification) {
        // Escape goes back, Space plays and pauses (not while typing), ⌘F searches.
        // The DJ Deck also takes keys being let go (cue and hot cues play while held).
        keys = NSEvent.addLocalMonitorForEvents(matching: [.keyDown, .keyUp]) { event in
            let used = MainActor.assumeIsolated { AppModel.shared.key(event) }
            return used ? nil : event
        }
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }
}
