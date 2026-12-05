import SwiftUI

/// Settings: your name (the DJ uses it), the backdrop, Automix, the DJ's mood, and servers.
struct SettingsView: View {
    @EnvironmentObject var model: AppModel
    @State private var name = ""
    @State private var settings: JSON = [:]
    private static let moods = [("normal", "Normal"), ("hype", "Hype"), ("chill", "Chill"), ("sassy", "Sassy"),
                                ("angry", "Angry"), ("sad", "Sad"), ("funny", "Funny")]

    var body: some View {
        Form {
            Section("You") {
                TextField("What Finstack calls you", text: $name)
                    .onSubmit { _ = Core.shared.callNow("settings.set", ["key": "profile.name", "value": name.trimmingCharacters(in: .whitespaces)]) }
                Picker("Backdrop", selection: $model.backdrop) {
                    ForEach(Backdrop.choices, id: \.0) { Text($0.1).tag($0.0) }
                }
            }
            Section("Music") {
                Toggle("Automix: blend every song into the next", isOn: setting("automix"))
                Toggle("Shuffles put songs that mix side by side", isOn: setting("automixOrder"))
                Picker("The DJ's mood", selection: Binding(get: { settings.s("djMood").isEmpty ? "normal" : settings.s("djMood") },
                                                          set: { change("djMood", $0) })) {
                    ForEach(Self.moods, id: \.0) { Text($0.1).tag($0.0) }
                }
            }
            Section("Servers") {
                ForEach(Array(model.accounts.enumerated()), id: \.offset) { _, a in
                    HStack {
                        Text("\(a.o("server").s("name")) · \(a.s("userName"))")
                        Spacer()
                        Button("Sign Out") {
                            Task {
                                _ = try? await Core.shared.call("accounts.remove", ["accountId": a.id])
                                await model.refresh()
                            }
                        }
                    }
                }
            }
        }
        .formStyle(.grouped)
        .scrollContentBackground(.hidden)
        .onAppear {
            name = Core.shared.callNow("settings.get", ["key": "profile.name", "default": ""]) as? String ?? ""
            settings = Core.shared.callNow("music.settings.get") as? JSON ?? [:]
        }
    }

    private func setting(_ key: String) -> Binding<Bool> {
        Binding(get: { settings.b(key) }, set: { change(key, $0) })
    }

    private func change(_ key: String, _ value: Any) {
        _ = Core.shared.callNow("music.settings.set", [key: value])
        settings = Core.shared.callNow("music.settings.get") as? JSON ?? settings
    }
}
