import AppKit
import CFirefin
import Foundation
import Security

typealias JSON = [String: Any]

struct CoreError: LocalizedError {
    let message: String
    init(_ message: String) { self.message = message }
    var errorDescription: String? { message }
}

/// The C++ core (core/include/firefin/firefin.h): commands go in and answers come back as JSON, events arrive on
/// the main thread. Requests to servers go through URLSession; sign-in tokens are kept in the Keychain.
final class Core: @unchecked Sendable {
    static let shared = Core()

    private var core: OpaquePointer?
    private let queue = DispatchQueue(label: "firefin.core", qos: .userInitiated, attributes: .concurrent)
    /// The core's events ("music.state", "video.state", ...), on the main thread.
    var onEvent: ((String, Any?) -> Void)?
    private(set) var startProblem: String?

    private init() {
        let fm = FileManager.default
        let dir = fm.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0].appendingPathComponent("Firefin")
        try? fm.createDirectory(at: dir, withIntermediateDirectories: true)
        let version = Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String ?? "0.1.0"
        let config: JSON = ["dataDir": dir.path, "platform": "macos", "deviceName": Host.current().localizedName ?? "Mac",
                            "clientName": "Firefin", "clientVersion": version]
        let text = String(data: (try? JSONSerialization.data(withJSONObject: config)) ?? Data(), encoding: .utf8) ?? "{}"
        var error: UnsafeMutablePointer<CChar>?
        core = ff_core_create(text, &error)
        if let error {
            startProblem = String(cString: error)
            ff_string_free(error)
        }
        guard let core else { return }
        let me = Unmanaged.passUnretained(self).toOpaque()

        ff_core_set_event_sink(core, { user, type, json in
            guard let user, let type else { return }
            let me = Unmanaged<Core>.fromOpaque(user).takeUnretainedValue()
            let name = String(cString: type)
            let data = json.flatMap { try? JSONSerialization.jsonObject(with: Data(String(cString: $0).utf8), options: [.fragmentsAllowed]) }
            DispatchQueue.main.async { me.onEvent?(name, data) }
        }, me)

        // Server requests through URLSession (the system's proxies, certificates and network rules).
        ff_core_set_http(core, { _, request, reply in
            guard let request, let reply else { return }
            let r = request.pointee
            guard let address = r.url, let url = URL(string: String(cString: address)) else {
                ff_http_reply_fail(reply, "That address can't be used")
                return
            }
            var q = URLRequest(url: url, timeoutInterval: Double(max(r.timeout_ms, 1000)) / 1000)
            q.httpMethod = r.method.map { String(cString: $0) } ?? "GET"
            if let headers = r.headers {
                for line in String(cString: headers).split(separator: "\n") {
                    guard let colon = line.firstIndex(of: ":") else { continue }
                    q.setValue(line[line.index(after: colon)...].trimmingCharacters(in: .whitespaces),
                               forHTTPHeaderField: String(line[..<colon]))
                }
            }
            if let body = r.body, r.body_len > 0 { q.httpBody = Data(bytes: body, count: r.body_len) }
            let done = DispatchSemaphore(value: 0)
            let answer = HttpAnswer()
            URLSession.shared.dataTask(with: q) { data, response, error in
                answer.data = data
                answer.response = response
                answer.error = error
                done.signal()
            }.resume()
            done.wait()
            guard let http = answer.response as? HTTPURLResponse else {
                ff_http_reply_fail(reply, answer.error?.localizedDescription ?? "No answer")
                return
            }
            let headers = http.allHeaderFields.map { "\($0.key): \($0.value)" }.joined(separator: "\n")
            let body = answer.data ?? Data()
            body.withUnsafeBytes { bytes in
                ff_http_reply_set(reply, Int32(http.statusCode), headers, bytes.baseAddress?.assumingMemoryBound(to: CChar.self), body.count)
            }
        }, me)

        // Sign-in tokens in the Keychain.
        var store = ff_secret_store(
            user: me,
            get: { _, key, reply in
                guard let key, let reply, let value = Keychain.get(String(cString: key)) else { return }
                ff_secret_reply_set(reply, value)
            },
            put: { _, key, value in
                guard let key, let value else { return }
                Keychain.put(String(cString: key), String(cString: value))
            },
            remove: { _, key in
                guard let key else { return }
                Keychain.remove(String(cString: key))
            })
        ff_core_set_secrets(core, &store)

        // Remote control's WebSockets through URLSession too (SocketConn, in Connect.swift).
        var sockets = ff_socket_host(
            user: me,
            open: { _, url, headers, socket in
                guard let url, let socket, let address = URL(string: String(cString: url)) else { return nil }
                let conn = SocketConn(socket: socket)
                conn.start(address, headers: headers.map { String(cString: $0) } ?? "")
                return Unmanaged.passRetained(conn).toOpaque()
            },
            send: { _, handle, text in
                guard let handle, let text else { return 0 }
                return Unmanaged<SocketConn>.fromOpaque(handle).takeUnretainedValue().send(String(cString: text)) ? 1 : 0
            },
            close: { _, handle in
                guard let handle else { return }
                Unmanaged<SocketConn>.fromOpaque(handle).takeRetainedValue().close()
            })
        ff_core_set_sockets(core, &sockets)
    }

    /// Runs a command off the main thread; the answer's "result", or the core's message as the error.
    func call(_ method: String, _ params: JSON = [:]) async throws -> Any {
        try await withCheckedThrowingContinuation { cont in
            queue.async { [core] in
                guard let core else {
                    cont.resume(throwing: CoreError("Firefin couldn't start"))
                    return
                }
                let text = (try? JSONSerialization.data(withJSONObject: params)).flatMap { String(data: $0, encoding: .utf8) } ?? "{}"
                guard let out = ff_core_call(core, method, text) else {
                    cont.resume(throwing: CoreError("No answer"))
                    return
                }
                let answer = String(cString: out)
                ff_string_free(out)
                guard let obj = (try? JSONSerialization.jsonObject(with: Data(answer.utf8))) as? JSON else {
                    cont.resume(throwing: CoreError("An answer that couldn't be read"))
                    return
                }
                if obj["ok"] as? Bool == true {
                    cont.resume(returning: obj["result"] ?? NSNull())
                } else {
                    cont.resume(throwing: CoreError((obj["error"] as? JSON)?["message"] as? String ?? "Something went wrong"))
                }
            }
        }
    }

    /// An object answer, or an empty one.
    func obj(_ method: String, _ params: JSON = [:]) async throws -> JSON {
        (try await call(method, params) as? JSON) ?? [:]
    }

    /// For quick commands (settings) where waiting a moment on the main thread is fine.
    func callNow(_ method: String, _ params: JSON = [:]) -> Any? {
        guard let core else { return nil }
        let text = (try? JSONSerialization.data(withJSONObject: params)).flatMap { String(data: $0, encoding: .utf8) } ?? "{}"
        guard let out = ff_core_call(core, method, text) else { return nil }
        let answer = String(cString: out)
        ff_string_free(out)
        guard let obj = (try? JSONSerialization.jsonObject(with: Data(answer.utf8))) as? JSON, obj["ok"] as? Bool == true else { return nil }
        return obj["result"]
    }

    /// Where films and shows draw: an NSView (its pointer, as libmpv takes it), or nil to stop.
    func setVideoView(_ view: NSView?) {
        guard let core else { return }
        guard let view else {
            ff_core_video_window(core, 0, 0, 0)
            return
        }
        let pointer = Int64(Int(bitPattern: Unmanaged.passUnretained(view).toOpaque()))
        let size = view.convertToBacking(view.bounds.size)
        ff_core_video_window(core, pointer, Int32(size.width), Int32(size.height))
    }
}

/// One URLSession answer, handed from its callback to the waiting core thread.
final class HttpAnswer: @unchecked Sendable {
    var data: Data?
    var response: URLResponse?
    var error: Error?
}

/// Sign-in tokens as generic passwords for the service "Firefin".
enum Keychain {
    private static func query(_ key: String) -> [String: Any] {
        [kSecClass as String: kSecClassGenericPassword, kSecAttrService as String: "Firefin", kSecAttrAccount as String: key]
    }

    static func get(_ key: String) -> String? {
        var q = query(key)
        q[kSecReturnData as String] = true
        q[kSecMatchLimit as String] = kSecMatchLimitOne
        var out: AnyObject?
        guard SecItemCopyMatching(q as CFDictionary, &out) == errSecSuccess, let data = out as? Data else { return nil }
        return String(data: data, encoding: .utf8)
    }

    static func put(_ key: String, _ value: String) {
        let data = Data(value.utf8)
        if SecItemUpdate(query(key) as CFDictionary, [kSecValueData as String: data] as CFDictionary) == errSecItemNotFound {
            var q = query(key)
            q[kSecValueData as String] = data
            SecItemAdd(q as CFDictionary, nil)
        }
    }

    static func remove(_ key: String) {
        SecItemDelete(query(key) as CFDictionary)
    }

    /// Copies every token kept under another service (the old name's) to this one, keeping any already here.
    static func copy(fromService old: String) {
        let all: [String: Any] = [kSecClass as String: kSecClassGenericPassword, kSecAttrService as String: old,
                                  kSecReturnAttributes as String: true, kSecMatchLimit as String: kSecMatchLimitAll]
        var out: AnyObject?
        guard SecItemCopyMatching(all as CFDictionary, &out) == errSecSuccess, let items = out as? [[String: Any]] else { return }
        for item in items {
            guard let key = item[kSecAttrAccount as String] as? String, get(key) == nil else { continue }
            let one: [String: Any] = [kSecClass as String: kSecClassGenericPassword, kSecAttrService as String: old,
                                      kSecAttrAccount as String: key, kSecReturnData as String: true,
                                      kSecMatchLimit as String: kSecMatchLimitOne]
            var data: AnyObject?
            if SecItemCopyMatching(one as CFDictionary, &data) == errSecSuccess, let data = data as? Data,
               let value = String(data: data, encoding: .utf8) {
                put(key, value)
            }
        }
    }
}

/// Firefin was called Finstack. The first start brings the old app's things over, once: its folder (the database with
/// the sign-ins and the libraries), its settings, and the sign-in tokens kept in the Keychain as "Finstack".
enum OldName {
    static func moveOver() {
        let defaults = UserDefaults.standard
        guard !defaults.bool(forKey: "oldNameMoved") else { return }
        let fm = FileManager.default
        let support = fm.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        let old = support.appendingPathComponent("Finstack"), new = support.appendingPathComponent("Firefin")
        if !fm.fileExists(atPath: new.path) && fm.fileExists(atPath: old.path) {
            try? fm.moveItem(at: old, to: new)
        }
        if let settings = defaults.persistentDomain(forName: "com.andy.finstack") {
            for (key, value) in settings where defaults.object(forKey: key) == nil { defaults.set(value, forKey: key) }
        }
        Keychain.copy(fromService: "Finstack")
        defaults.set(true, forKey: "oldNameMoved")
    }
}

// Reading the core's JSON.
extension Dictionary where Key == String, Value == Any {
    func s(_ key: String) -> String { self[key] as? String ?? "" }
    func i(_ key: String) -> Int { (self[key] as? NSNumber)?.intValue ?? 0 }
    func d(_ key: String) -> Double { (self[key] as? NSNumber)?.doubleValue ?? 0 }
    func b(_ key: String) -> Bool { (self[key] as? NSNumber)?.boolValue ?? false }
    func o(_ key: String) -> JSON { self[key] as? JSON ?? [:] }
    func a(_ key: String) -> [JSON] { self[key] as? [JSON] ?? [] }

    /// A film, show, album or song's picture.
    var image: URL? {
        let images = o("images")
        let s = [images.s("primary"), images.s("seriesPrimary"), images.s("thumb")].first { !$0.isEmpty } ?? ""
        return URL(string: s)
    }
    var backdrop: URL? { URL(string: o("images").s("backdrop")) }
    var logo: URL? { URL(string: o("images").s("logo")) }
    /// Who a song or album is by.
    var artistLine: String {
        let names = a("artists").map { $0.s("name") }.filter { !$0.isEmpty }
        return names.isEmpty ? s("albumArtist") : names.joined(separator: ", ")
    }
    var id: String { s("id") }
}

func clock(_ ms: Int) -> String {
    let s = max(0, ms / 1000)
    return s >= 3600 ? String(format: "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60) : String(format: "%d:%02d", s / 60, s % 60)
}
