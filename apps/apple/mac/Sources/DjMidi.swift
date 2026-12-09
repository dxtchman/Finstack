import CoreMIDI
import Foundation
import SwiftUI

/// DJ controllers over CoreMIDI for the DJ Deck: every MIDI source's notes and control changes go to the core
/// (dj.deck.midi), which maps them; the names of the controllers go with them (dj.deck.midi.devices); the core's
/// dj.deck.lights messages come back here and go out to the controllers to light their buttons.
final class DjMidi: @unchecked Sendable {
    static let shared = DjMidi()

    private var client = MIDIClientRef()
    private var input = MIDIPortRef()
    private var output = MIDIPortRef()
    private var connected: [MIDIEndpointRef] = []
    private var names: [String] = []
    private var running = false
    /// Messages go to the core one batch after another, in the order they came.
    private let queue = DispatchQueue(label: "firefin.midi")
    /// The status byte last seen (running status), on CoreMIDI's thread.
    private var status: UInt8 = 0

    /// When the DJ Deck opens: connects to every controller and keeps doing so as they come and go.
    func start() {
        guard !running else { return }
        running = true
        if client == 0 {
            let made = MIDIClientCreateWithBlock("Firefin" as CFString, &client) { [weak self] note in
                guard note.pointee.messageID == .msgSetupChanged else { return }
                DispatchQueue.main.async { self?.connectAll() }
            }
            guard made == noErr else {
                running = false
                return
            }
            MIDIInputPortCreateWithBlock(client, "Firefin DJ Deck in" as CFString, &input) { [weak self] list, _ in
                self?.received(list)
            }
            MIDIOutputPortCreate(client, "Firefin DJ Deck out" as CFString, &output)
        }
        connectAll()
    }

    /// When the DJ Deck closes: lets go of the controllers.
    func stop() {
        guard running else { return }
        running = false
        for source in connected { MIDIPortDisconnectSource(input, source) }
        connected = []
        names = []
        queue.async { _ = Core.shared.callNow("dj.deck.midi.devices", ["names": [String]()]) }
    }

    /// Connects every source not yet connected and tells the core which controllers there are now.
    private func connectAll() {
        guard running, client != 0 else { return }
        for source in connected { MIDIPortDisconnectSource(input, source) }
        connected = []
        var found: [String] = []
        for i in 0..<MIDIGetNumberOfSources() {
            let source = MIDIGetSource(i)
            guard source != 0 else { continue }
            if MIDIPortConnectSource(input, source, nil) == noErr {
                connected.append(source)
                found.append(Self.name(source))
            }
        }
        names = found
        queue.async { _ = Core.shared.callNow("dj.deck.midi.devices", ["names": found]) }
    }

    private static func name(_ object: MIDIObjectRef) -> String {
        var name: Unmanaged<CFString>?
        if MIDIObjectGetStringProperty(object, kMIDIPropertyDisplayName, &name) == noErr, let n = name?.takeRetainedValue() {
            return n as String
        }
        return "MIDI controller"
    }

    /// A packet list from a controller: its three-byte channel messages (notes and control changes) to the core.
    private func received(_ list: UnsafePointer<MIDIPacketList>) {
        var messages: [[Int]] = []
        guard let packetOffset = MemoryLayout<MIDIPacketList>.offset(of: \MIDIPacketList.packet),
              let dataOffset = MemoryLayout<MIDIPacket>.offset(of: \MIDIPacket.data) else { return }
        var packet = (UnsafeRawPointer(list) + packetOffset).assumingMemoryBound(to: MIDIPacket.self)
        for _ in 0..<list.pointee.numPackets {
            let length = Int(packet.pointee.length)
            let bytes = (UnsafeRawPointer(packet) + dataOffset).assumingMemoryBound(to: UInt8.self)
            var i = 0
            var data: [UInt8] = []
            while i < length {
                let b = bytes[i]
                i += 1
                if b >= 0xF8 { continue }  // clock and the like, in between anything
                if b >= 0xF0 {
                    // System messages (and their data) aren't the deck's.
                    status = 0
                    data = []
                    continue
                }
                if b & 0x80 != 0 {
                    status = b
                    data = []
                    continue
                }
                guard status != 0 else { continue }
                data.append(b)
                let type = status & 0xF0
                let need = (type == 0xC0 || type == 0xD0) ? 1 : 2
                if data.count == need {
                    if type == 0x80 || type == 0x90 || type == 0xB0 {
                        messages.append([Int(status), Int(data[0]), Int(data[1])])
                    }
                    data = []
                }
            }
            packet = UnsafePointer(MIDIPacketNext(packet))
        }
        guard !messages.isEmpty else { return }
        queue.async { _ = Core.shared.callNow("dj.deck.midi", ["messages": messages]) }
    }

    /// The core's lights ([[status, data1, data2], ...]) to the controllers' own inputs.
    func send(_ messages: [[Int]]) {
        guard running, output != 0, !messages.isEmpty else { return }
        var targets: [MIDIEndpointRef] = []
        for i in 0..<MIDIGetNumberOfDestinations() {
            let dest = MIDIGetDestination(i)
            if dest != 0, names.contains(Self.name(dest)) { targets.append(dest) }
        }
        guard !targets.isEmpty else { return }
        for m in messages where m.count >= 3 {
            let bytes: [UInt8] = [UInt8(m[0] & 0xFF), UInt8(m[1] & 0x7F), UInt8(m[2] & 0x7F)]
            var list = MIDIPacketList()
            withUnsafeMutablePointer(to: &list) { lp in
                let first = MIDIPacketListInit(lp)
                _ = MIDIPacketListAdd(lp, MemoryLayout<MIDIPacketList>.size, first, 0, bytes.count, bytes)
                for dest in targets { MIDISend(output, dest, lp) }
            }
        }
    }
}

/// The DJ Deck's icon: a two-deck DJ controller seen from above (two jog wheels, the mixer's two faders and the
/// crossfader between them), the details cut out of it. Fill it with FillStyle(eoFill: true).
struct DjDeckIcon: Shape {
    func path(in rect: CGRect) -> Path {
        let s = min(rect.width, rect.height) / 24
        let ox = rect.minX + (rect.width - 24 * s) / 2
        let oy = rect.minY + (rect.height - 24 * s) / 2
        func box(_ x0: CGFloat, _ y0: CGFloat, _ x1: CGFloat, _ y1: CGFloat) -> CGRect {
            CGRect(x: ox + x0 * s, y: oy + y0 * s, width: (x1 - x0) * s, height: (y1 - y0) * s)
        }
        var p = Path()
        // The controller.
        p.addRoundedRect(in: box(1, 5, 23, 19), cornerSize: CGSize(width: 3 * s, height: 3 * s))
        // The jog wheels: a gap round each, the wheel, and its middle.
        for cx: CGFloat in [6.4, 17.6] {
            for r: CGFloat in [4.2, 3.0, 1.0] {
                p.addEllipse(in: box(cx - r, 12 - r, cx + r, 12 + r))
            }
        }
        // The mixer: two channel faders and the crossfader under them.
        p.addRoundedRect(in: box(10.75, 8, 11.65, 13.6), cornerSize: CGSize(width: 0.45 * s, height: 0.45 * s))
        p.addRoundedRect(in: box(12.35, 8, 13.25, 13.6), cornerSize: CGSize(width: 0.45 * s, height: 0.45 * s))
        p.addRoundedRect(in: box(10.6, 15.3, 13.4, 16.3), cornerSize: CGSize(width: 0.5 * s, height: 0.5 * s))
        return p
    }
}
