import SwiftUI
import UniformTypeIdentifiers

/// Setting up: your server, signing in, then (only if you want) folders of music on this Mac. Finstack reads
/// nothing else here: only the folders you pick, through the system's own folder picker.
struct ServerSetup: View {
    @EnvironmentObject var model: AppModel
    @State private var step = 0
    @State private var address = ""
    @State private var server: JSON?
    @State private var user = ""
    @State private var password = ""
    @State private var busy = false
    @State private var error = ""
    @State private var folders: [String] = []
    @State private var picking = false

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text(step == 2 ? "Music on this Mac" : "Welcome to Finstack").font(.largeTitle.bold())
            Text(step == 0 ? "Your films, shows and music from your own server. Where is it?"
                 : step == 1 ? "Sign in to \(server?.s("name") ?? "your server")."
                 : "Want to add songs saved on this Mac too? Pick the folders they're in. Finstack only reads the folders you pick.")
                .foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            if step == 0 {
                TextField("Server address (192.168.1.20 or https://media.example.com)", text: $address).onSubmit(discover)
            } else if step == 1 {
                TextField("Username", text: $user)
                SecureField("Password", text: $password).onSubmit(signIn)
            } else {
                ForEach(folders, id: \.self) { f in Label(f, systemImage: "folder").lineLimit(1).truncationMode(.middle) }
                Button("Add a Folder…") { picking = true }
            }
            if !error.isEmpty { Text(error).foregroundStyle(.red) }
            HStack {
                if step == 1 { Button("Back") { step = 0 } }
                Spacer()
                Button(busy ? "…" : step == 2 ? (folders.isEmpty ? "Not Now" : "Done") : "Next") {
                    step == 0 ? discover() : step == 1 ? signIn() : finish()
                }
                .keyboardShortcut(.defaultAction)
                .disabled(busy || (step == 0 && address.trimmingCharacters(in: .whitespaces).isEmpty) || (step == 1 && user.isEmpty))
            }
        }
        .textFieldStyle(.roundedBorder)
        .padding(28).frame(width: 480).glass(22)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .fileImporter(isPresented: $picking, allowedContentTypes: [.folder], allowsMultipleSelection: true) { result in
            if case .success(let urls) = result {
                for u in urls where !folders.contains(u.path) { folders.append(u.path) }
            }
        }
    }

    private func discover() {
        busy = true; error = ""
        Task {
            do {
                server = try await Core.shared.obj("server.discover", ["address": address.trimmingCharacters(in: .whitespaces)])
                step = 1
            } catch { self.error = error.localizedDescription }
            busy = false
        }
    }

    private func signIn() {
        guard let server else { return }
        busy = true; error = ""
        Task {
            do {
                _ = try await Core.shared.call("auth.signIn", ["server": server, "username": user, "password": password])
                step = 2
            } catch { self.error = error.localizedDescription }
            busy = false
        }
    }

    private func finish() {
        _ = Core.shared.callNow("settings.set", ["key": "local.folders", "value": folders])
        Task { await model.refresh() }
    }
}
