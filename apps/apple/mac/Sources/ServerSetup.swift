import AppKit
import SwiftUI
import UniformTypeIdentifiers

/// Connecting a server: its address, then signing in (a password, Quick Connect, or Plex's code).
struct ServerSetup: View {
    @EnvironmentObject var model: AppModel
    @State private var address = ""
    @State private var username = ""
    @State private var password = ""
    @State private var found: JSON?
    @State private var busy = false
    @State private var error: String?
    @State private var quickConnect = false
    @State private var request: JSON?

    var body: some View {
        let canCancel = !model.accounts.isEmpty
        ScrollView {
            VStack(alignment: .leading, spacing: 0) {
                Text("Finstack").font(.system(size: 40, weight: .bold)).tracking(-0.6).foregroundStyle(G.text)
                Text(canCancel ? "Add another server" : "Connect your media server").font(.titleMedium).foregroundStyle(G.dim)
                    .padding(.top, 4).padding(.bottom, 28)
                FieldLabel(text: "Server address")
                GlassField(text: $address, placeholder: "192.168.1.20 or media.example.com")
                    .onSubmit(find)
                    .onChange(of: address) { _, _ in
                        found = nil
                        error = nil
                    }
                if let server = found {
                    ServerCard(server: server)
                    serverPart(server)
                } else {
                    WhitePill(text: "Find server", busy: busy, height: 50, wide: true, action: find)
                        .disabled(address.trimmingCharacters(in: .whitespaces).isEmpty || busy)
                        .padding(.top, 16)
                }
                if let error {
                    Text(error).font(.bodyMedium).foregroundStyle(G.error).padding(.top, 16)
                        .fixedSize(horizontal: false, vertical: true)
                }
                if canCancel {
                    Button { model.addingServer = false } label: {
                        Text("Cancel").font(.labelLarge).foregroundStyle(G.dim).padding(.vertical, 8)
                    }
                    .buttonStyle(PressStyle())
                    .padding(.top, 10)
                }
            }
            .frame(maxWidth: 440)
            .padding(32)
            .floatingGlass(RoundedRectangle(cornerRadius: 28, style: .continuous), tint: 0.35)
            .frame(maxWidth: .infinity)
            .padding(.vertical, 60)
        }
        .animation(.easeOut(duration: 0.25), value: found?.s("id"))
        .animation(.easeOut(duration: 0.25), value: request?.s("code"))
        .task(id: request?.s("secret") ?? "") { await waitForApproval() }
    }

    @ViewBuilder
    private func serverPart(_ server: JSON) -> some View {
        let supported = server.b("supported")
        let plex = server.s("kind") == "plex"
        if let request {
            QuickConnectCard(code: request.s("code"), plex: plex) { self.request = nil }
        } else if supported && plex {
            Text("Plex signs in with a code: you type it at plex.tv/link, where you're signed in to Plex.")
                .font(.bodyMedium).foregroundStyle(G.text).padding(.top, 16)
                .fixedSize(horizontal: false, vertical: true)
            WhitePill(text: "Sign in with a code", busy: busy, height: 50, wide: true, action: startQuickConnect)
                .disabled(busy).padding(.top, 16)
        } else if supported {
            FieldLabel(text: "Username").padding(.top, 16)
            GlassField(text: $username, placeholder: "Username")
            FieldLabel(text: "Password").padding(.top, 12)
            GlassField(text: $password, placeholder: "Password", secure: true)
                .onSubmit(signIn)
            WhitePill(text: "Sign in", busy: busy, height: 50, wide: true, action: signIn)
                .disabled(username.trimmingCharacters(in: .whitespaces).isEmpty || busy)
                .padding(.top, 16)
            if quickConnect {
                GlassPill(text: "Use Quick Connect", height: 50, wide: true, action: startQuickConnect)
                    .disabled(busy).padding(.top, 12)
            }
        }
    }

    private func find() {
        let a = address.trimmingCharacters(in: .whitespaces)
        guard !a.isEmpty, !busy else { return }
        busy = true
        error = nil
        found = nil
        Task {
            do {
                let server = try await Core.shared.obj("server.discover", ["address": a])
                found = server
                quickConnect = false
                if server.b("supported") && server.s("kind") != "plex" {
                    let r = try? await Core.shared.obj("auth.quickConnect.available", ["server": server])
                    quickConnect = r?.b("available") ?? false
                }
            } catch {
                self.error = error.localizedDescription
            }
            busy = false
        }
    }

    private func signIn() {
        guard let server = found, !username.trimmingCharacters(in: .whitespaces).isEmpty, !busy else { return }
        busy = true
        error = nil
        Task {
            do {
                _ = try await Core.shared.call("auth.signIn", ["server": server, "username": username.trimmingCharacters(in: .whitespaces),
                                                               "password": password])
                password = ""
                await model.signedIn()
            } catch {
                self.error = error.localizedDescription
            }
            busy = false
        }
    }

    private func startQuickConnect() {
        guard let server = found, !busy else { return }
        busy = true
        error = nil
        Task {
            do {
                var r = try await Core.shared.obj("auth.quickConnect.start", ["server": server])
                if r.o("server").isEmpty { r["server"] = server }
                request = r
            } catch {
                self.error = error.localizedDescription
            }
            busy = false
        }
    }

    /// While a code shows, ask every few seconds whether it was approved.
    private func waitForApproval() async {
        guard let r = request else { return }
        while !Task.isCancelled {
            try? await Task.sleep(nanoseconds: 3_000_000_000)
            guard !Task.isCancelled else { return }
            do {
                let answer = try await Core.shared.obj("auth.quickConnect.check", ["server": r.o("server"), "secret": r.s("secret")])
                if answer.b("approved") {
                    request = nil
                    await model.signedIn()
                    return
                }
            } catch {
                self.error = error.localizedDescription
                request = nil
                return
            }
        }
    }
}

struct FieldLabel: View {
    let text: String

    var body: some View {
        Text(text).font(.labelMedium).foregroundStyle(G.dim).padding(.leading, 6).padding(.bottom, 6)
    }
}

/// The server found: its name, kind, version and address (and why not, when it can't be used).
struct ServerCard: View {
    let server: JSON

    var body: some View {
        HStack(alignment: .top, spacing: 14) {
            Image(systemName: "server.rack").font(.system(size: 20)).foregroundStyle(G.accent).padding(.top, 2)
            VStack(alignment: .leading, spacing: 2) {
                Text(server.s("name")).font(.titleMedium).foregroundStyle(G.text)
                Text("\(server.s("kindName")) \(server.s("version"))  ·  \(server.s("url"))").font(.bodySmall).foregroundStyle(G.dim)
                    .lineLimit(2)
                if !server.b("supported") && !server.s("note").isEmpty {
                    Text(server.s("note")).font(.bodyMedium).foregroundStyle(G.text).padding(.top, 8)
                        .fixedSize(horizontal: false, vertical: true)
                }
            }
            Spacer(minLength: 0)
        }
        .padding(16)
        .glassCard(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
        .padding(.top, 16)
        .transition(.opacity)
    }
}

/// The code to approve on a device that's already signed in (or, for Plex, to type at plex.tv/link), shown while
/// the screen waits for it.
struct QuickConnectCard: View {
    let code: String
    let plex: Bool
    let cancel: () -> Void

    var body: some View {
        VStack(spacing: 0) {
            Text(plex ? "Your Plex code" : "Quick Connect code").font(.titleSmall).foregroundStyle(G.dim)
            Text(plex ? code : spaced(code)).font(.system(size: 44, weight: .bold)).tracking(4).foregroundStyle(G.accent)
                .textSelection(.enabled)
                .padding(.vertical, 12)
            Text(plex ? "Go to plex.tv/link on any device where you're signed in to Plex, and enter this code."
                 : "On a phone, TV or browser that's already signed in, open your profile, choose Quick Connect and enter this code.")
                .font(.bodyMedium).foregroundStyle(G.text).multilineTextAlignment(.center)
                .fixedSize(horizontal: false, vertical: true)
            HStack(spacing: 12) {
                ProgressView().controlSize(.small).tint(G.accent)
                Text("Waiting for approval").font(.bodySmall).foregroundStyle(G.dim)
            }
            .padding(.top, 16)
            Button(action: cancel) {
                Text(plex ? "Cancel" : "Use a password instead").font(.labelLarge).foregroundStyle(G.dim).padding(8)
            }
            .buttonStyle(PressStyle())
            .padding(.top, 4)
        }
        .padding(20)
        .frame(maxWidth: .infinity)
        .glassCard(RoundedRectangle(cornerRadius: G.cardRadius, style: .continuous))
        .padding(.top, 16)
    }

    private func spaced(_ s: String) -> String {
        var out = ""
        for (i, c) in s.enumerated() {
            if i > 0 && i % 3 == 0 { out.append(" ") }
            out.append(c)
        }
        return out
    }
}

/// The first-run setup: what Finstack calls you (the DJ and the other smart features use it), the look (Glass, with
/// a backdrop, changing as you pick), and folders of music on this Mac. Asked once; all of it can be changed later
/// in Profile and Music's Local section.
struct Welcome: View {
    @EnvironmentObject var model: AppModel
    @State private var step = 0
    @State private var name = ""
    @State private var picking = false

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            HStack(spacing: 6) {
                ForEach(0..<3, id: \.self) { i in
                    Capsule().fill(i <= step ? G.accent : G.dim.opacity(0.3))
                        .frame(width: i == step ? 22 : 8, height: 8)
                }
            }
            .animation(.spring(response: 0.35, dampingFraction: 0.8), value: step)
            .padding(.bottom, 20)
            Group {
                switch step {
                case 0:
                    VStack(alignment: .leading, spacing: 0) {
                        Text("Welcome to Finstack").font(.system(size: 28, weight: .bold)).foregroundStyle(G.text)
                        Text("Your films, shows and music in one place. First, what should Finstack call you? The DJ and the other smart features use it.")
                            .font(.bodyLarge).foregroundStyle(G.dim).padding(.top, 8).padding(.bottom, 20)
                            .fixedSize(horizontal: false, vertical: true)
                        GlassField(text: $name, placeholder: "Your name").onSubmit(next)
                    }
                case 1:
                    VStack(alignment: .leading, spacing: 0) {
                        Text(name.trimmingCharacters(in: .whitespaces).isEmpty ? "Pick a look" : "Pick a look, \(name.trimmingCharacters(in: .whitespaces))")
                            .font(.system(size: 28, weight: .bold)).foregroundStyle(G.text)
                        Text("Glass is the look. Everything changes as you click.").font(.bodyLarge).foregroundStyle(G.dim)
                            .padding(.top, 8).padding(.bottom, 20)
                        Text("Backdrop").font(.titleSmall).foregroundStyle(G.text).padding(.bottom, 10)
                        BackdropPicker()
                    }
                default:
                    VStack(alignment: .leading, spacing: 0) {
                        Image(systemName: "music.note.house.fill").font(.system(size: 36)).foregroundStyle(G.accent)
                        Text("Music on this Mac").font(.system(size: 28, weight: .bold)).foregroundStyle(G.text).padding(.top, 12)
                        Text("Finstack can also play the songs saved on this Mac, in the Local section of Music. It only reads the folders you pick, nothing else on this Mac. You can do this later too.")
                            .font(.bodyLarge).foregroundStyle(G.dim).padding(.top, 8)
                            .fixedSize(horizontal: false, vertical: true)
                    }
                }
            }
            .transition(.opacity.combined(with: .offset(x: 30)))
            .id(step)
            HStack(spacing: 10) {
                if step > 0 {
                    Button { withAnimation { step -= 1 } } label: { Text("Back").font(.labelLarge).foregroundStyle(G.dim).padding(8) }
                        .buttonStyle(PressStyle())
                }
                if step == 2 {
                    Button { model.welcomeDone = true } label: { Text("Not now").font(.labelLarge).foregroundStyle(G.dim).padding(8) }
                        .buttonStyle(PressStyle())
                }
                Spacer()
                WhitePill(text: step == 0 ? (name.trimmingCharacters(in: .whitespaces).isEmpty ? "Skip" : "Next") : step == 1 ? "Next" : "Add my music",
                          height: 44) {
                    if step == 2 { picking = true } else { next() }
                }
                .keyboardShortcut(.defaultAction)
            }
            .padding(.top, 28)
        }
        .frame(maxWidth: 520)
        .padding(32)
        .floatingGlass(RoundedRectangle(cornerRadius: 28, style: .continuous), tint: 0.35)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .onAppear {
            name = Core.shared.callNow("settings.get", ["key": "profile.name", "default": ""]) as? String ?? ""
        }
        .fileImporter(isPresented: $picking, allowedContentTypes: [.folder], allowsMultipleSelection: true) { result in
            if case .success(let urls) = result {
                var folders = Core.shared.callNow("settings.get", ["key": "local.folders", "default": []]) as? [String] ?? []
                for u in urls where !folders.contains(u.path) { folders.append(u.path) }
                _ = Core.shared.callNow("settings.set", ["key": "local.folders", "value": folders])
            }
            model.welcomeDone = true
        }
    }

    private func next() {
        if step == 0 {
            _ = Core.shared.callNow("settings.set", ["key": "profile.name", "value": name.trimmingCharacters(in: .whitespaces)])
        }
        withAnimation(.easeOut(duration: 0.25)) { step += 1 }
    }
}
