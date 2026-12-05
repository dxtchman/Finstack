import SwiftUI

/// Finstack for the Mac.
@main
struct FinstackApp: App {
    @NSApplicationDelegateAdaptor(AppDelegate.self) var delegate
    @StateObject private var model = AppModel.shared

    var body: some Scene {
        WindowGroup("Finstack") {
            ContentView()
                .environmentObject(model)
                .frame(minWidth: 960, minHeight: 620)
                .preferredColorScheme(.dark)
                .task { await model.refresh() }
        }
        .windowStyle(.hiddenTitleBar)
        .commands {
            CommandMenu("Playback") {
                Button(model.music.b("playing") ? "Pause" : "Play") { model.player("music.toggle") }
                    .keyboardShortcut(.space, modifiers: [])
                Button("Next Song") { model.player("music.next") }.keyboardShortcut(.rightArrow, modifiers: .command)
                Button("Previous Song") { model.player("music.previous") }.keyboardShortcut(.leftArrow, modifiers: .command)
            }
        }

        Settings {
            SettingsView().environmentObject(model).frame(width: 560, height: 520).preferredColorScheme(.dark)
        }
    }
}

final class AppDelegate: NSObject, NSApplicationDelegate {
    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }
}

/// The window: the sidebar and the page over the backdrop, the player bar along the bottom (as the Sonicwave
/// desktop app has it); server setup first when there's no server yet.
struct ContentView: View {
    @EnvironmentObject var model: AppModel

    var body: some View {
        ZStack(alignment: .top) {
            Backdrop()
            if !model.started {
                ProgressView()
            } else if model.accounts.isEmpty {
                ServerSetup()
            } else {
                VStack(spacing: 0) {
                    NavigationSplitView {
                        Sidebar()
                            .navigationSplitViewColumnWidth(min: 210, ideal: 232, max: 300)
                    } detail: {
                        ZStack {
                            Backdrop()
                            Group {
                                if let detail = model.detail {
                                    DetailView(detail: detail)
                                } else {
                                    page
                                }
                            }
                        }
                    }
                    if model.song != nil {
                        PlayerBar().padding(.horizontal, 12).padding(.bottom, 12).padding(.top, 6)
                    }
                }
            }
            if let problem = model.problem {
                Text(problem).padding(.horizontal, 18).padding(.vertical, 10).glassCapsule().padding(.top, 14)
                    .onTapGesture { model.problem = nil }
                    .transition(.move(edge: .top).combined(with: .opacity))
            }
        }
        .animation(.easeOut(duration: 0.2), value: model.problem)
        .sheet(isPresented: $model.showPlayer) {
            NowPlaying().environmentObject(model).frame(minWidth: 860, minHeight: 560)
        }
    }

    @ViewBuilder
    private var page: some View {
        switch model.page {
        case .media: MediaHome()
        case .settings: ScrollView { SettingsView().padding(24) }
        default: MusicSection(page: model.page).id(model.page)
        }
    }
}
