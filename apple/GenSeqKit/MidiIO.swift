import CoreMIDI
import GenSeqCore

/// A MIDI destination the sequencer can send to.
public struct MidiEndpointInfo: Identifiable, Hashable, Sendable {
    public let id: MIDIUniqueID
    public let name: String
}

/// What has come in over MIDI, for the musician to see where a connection stops: counts since launch, when the
/// last of each came (host ns, 0: never), and the source each last came from.
public struct MidiInputSeen: Sendable {
    public var clocks = 0, starts = 0, continues = 0, stops = 0, positions = 0, notes = 0, others = 0
    public var lastClock: UInt64 = 0, lastStart: UInt64 = 0, lastStop: UInt64 = 0, lastNote: UInt64 = 0
    public var clockFrom = "", startFrom = "", noteFrom = ""
}

/// Core MIDI for the sequencer: a virtual source other apps can listen to ("Numerus"), any number of
/// chosen destinations, and input from every source. Messages carry Core MIDI timestamps, so Core MIDI
/// delivers them at their time and the render thread's wake-up jitter is absorbed by the lookahead.
///
/// `send` is called on the real-time thread: it writes into a buffer allocated once and never allocates.
public final class MidiIO: @unchecked Sendable {
    private var client = MIDIClientRef()
    private var outPort = MIDIPortRef()
    private var inPort = MIDIPortRef()
    private(set) var source = MIDIEndpointRef()
    private let listSize = 64 * 1024
    private let list: UnsafeMutablePointer<MIDIEventList>
    private var destinations: [MIDIEndpointRef] = []          // replaced, never mutated, from the interface
    private var destDevices: [MIDIDeviceRef] = []             // the device each destination belongs to (0: none)
    private var playedOn: Set<MIDIDeviceRef> = []             // devices notes have come from: never monitored back to
    private let destLock = UnsafeMutablePointer<os_unfair_lock>.allocate(capacity: 1)
    private let monitorList: UnsafeMutablePointer<MIDIEventList>
    private let previewBuf = UnsafeMutablePointer<gs_midi>.allocate(capacity: 4096)
    private let monitorMode = UnsafeMutablePointer<Int32>.allocate(capacity: 1)
    private var seen = MidiInputSeen()                        // under seenLock; names filled in when asked
    private var clockSrc = MIDIEndpointRef(), startSrc = MIDIEndpointRef(), noteSrc = MIDIEndpointRef()
    private let seenLock = UnsafeMutablePointer<os_unfair_lock>.allocate(capacity: 1)

    /// What is heard of what the musician plays (voices on GS_MONITOR_PORT).
    public enum Monitor: Int32, CaseIterable, Sendable {
        case off = 0, device, out
        public var name: String { ["Off: my synth plays it", "On this iPad", "Sent to MIDI out"][Int(rawValue)] }
    }
    public var monitor: Monitor {
        get { Monitor(rawValue: OSAtomicAdd32(0, monitorMode)) ?? .device }
        set { OSAtomicCompareAndSwap32Barrier(monitorMode.pointee, newValue.rawValue, monitorMode); preview.sounding = previewNotes || newValue == .device }
    }
    private let previewAll = UnsafeMutablePointer<Int32>.allocate(capacity: 1)
    /// Whether the preview sound plays the music sent. Off, it still sounds what the musician plays in when the
    /// monitor is "On this iPad".
    public var previewNotes: Bool {
        get { OSAtomicAdd32(0, previewAll) != 0 }
        set { OSAtomicCompareAndSwap32Barrier(previewAll.pointee, newValue ? 1 : 0, previewAll); preview.sounding = newValue || monitor == .device }
    }
    /// Messages from other apps and controllers: (host ns, port, bytes). Set before `start`.
    public var onInput: ((UInt64, [UInt8]) -> Void)?
    /// The preview sound: hears what is sent, when the musician turns it on.
    public let preview = PreviewSynth()
    /// Called when the system's MIDI setup changes (a device is plugged in or removed).
    public var onSetupChanged: (() -> Void)?

    public init(name: String = "Numerus") throws {
        list = UnsafeMutableRawPointer.allocate(byteCount: listSize, alignment: 8).assumingMemoryBound(to: MIDIEventList.self)
        monitorList = UnsafeMutableRawPointer.allocate(byteCount: listSize, alignment: 8).assumingMemoryBound(to: MIDIEventList.self)
        monitorMode.initialize(to: Monitor.device.rawValue)
        previewAll.initialize(to: 0)
        destLock.initialize(to: os_unfair_lock())
        seenLock.initialize(to: os_unfair_lock())
        var status = MIDIClientCreateWithBlock(name as CFString, &client) { [weak self] note in
            if note.pointee.messageID == .msgSetupChanged { self?.onSetupChanged?() }
        }
        guard status == noErr else { throw MidiError.status("client", status) }
        status = MIDIOutputPortCreate(client, "\(name) Out" as CFString, &outPort)
        guard status == noErr else { throw MidiError.status("output port", status) }
        status = MIDISourceCreateWithProtocol(client, name as CFString, ._1_0, &source)
        guard status == noErr else { throw MidiError.status("virtual source", status) }
        status = MIDIInputPortCreateWithProtocol(client, "\(name) In" as CFString, ._1_0, &inPort) { [weak self] events, src in
            self?.received(events, from: MIDIEndpointRef(UInt(bitPattern: src)))
        }
        guard status == noErr else { throw MidiError.status("input port", status) }
        #if os(iOS)
        // the iPad's network session (Mac: Audio MIDI Setup → Network): on, and open to any Mac that connects,
        // so a DAW's notes and clock reach Numerus over Wi-Fi without another app turning the session on
        let net = MIDINetworkSession.default()
        if !net.isEnabled { net.isEnabled = true }
        net.connectionPolicy = .anyone
        #endif
        connectAllSources()
    }

    deinit {
        MIDIClientDispose(client)
        UnsafeMutableRawPointer(list).deallocate()
        UnsafeMutableRawPointer(monitorList).deallocate()
        previewBuf.deallocate()
        monitorMode.deallocate()
        previewAll.deallocate()
        destLock.deallocate()
        seenLock.deallocate()
    }

    // MARK: Destinations (interface thread)

    public static func availableDestinations() -> [MidiEndpointInfo] {
        (0..<MIDIGetNumberOfDestinations()).compactMap { i in
            let e = MIDIGetDestination(i)
            return e == 0 ? nil : MidiEndpointInfo(id: property(e, kMIDIPropertyUniqueID), name: displayName(e))
        }
    }

    public func setDestinations(_ ids: Set<MIDIUniqueID>) {
        var found: [MIDIEndpointRef] = [], devices: [MIDIDeviceRef] = []
        for i in 0..<MIDIGetNumberOfDestinations() {
            let e = MIDIGetDestination(i)
            if ids.contains(Self.property(e, kMIDIPropertyUniqueID)) { found.append(e); devices.append(Self.device(of: e)) }
        }
        os_unfair_lock_lock(destLock)
        destinations = found
        destDevices = devices
        os_unfair_lock_unlock(destLock)
    }

    /// The sources Numerus listens to, by name (every one but its own).
    public func sourceNames() -> [String] {
        (0..<MIDIGetNumberOfSources()).compactMap { i in
            let s = MIDIGetSource(i)
            return s == 0 || s == source ? nil : Self.displayName(s)
        }
    }
    /// What has come in so far (MidiInputSeen), with the names of the sources.
    public func inputSeen() -> MidiInputSeen {
        os_unfair_lock_lock(seenLock)
        var x = seen
        let (c, st, n) = (clockSrc, startSrc, noteSrc)
        os_unfair_lock_unlock(seenLock)
        if c != 0 { x.clockFrom = Self.displayName(c) }
        if st != 0 { x.startFrom = Self.displayName(st) }
        if n != 0 { x.noteFrom = Self.displayName(n) }
        return x
    }
    private func note(_ status: UInt8, _ ns: UInt64, _ src: MIDIEndpointRef) {
        os_unfair_lock_lock(seenLock)
        switch status {
        case 0xF8: seen.clocks += 1; seen.lastClock = ns; clockSrc = src
        case 0xFA: seen.starts += 1; seen.lastStart = ns; startSrc = src
        case 0xFB: seen.continues += 1; seen.lastStart = ns; startSrc = src
        case 0xFC: seen.stops += 1; seen.lastStop = ns; startSrc = src
        case 0xF2: seen.positions += 1
        case 0x80...0xEF: seen.notes += 1; seen.lastNote = ns; noteSrc = src
        default: seen.others += 1
        }
        os_unfair_lock_unlock(seenLock)
    }

    public func connectAllSources() {
        for i in 0..<MIDIGetNumberOfSources() {
            let s = MIDIGetSource(i)
            if s != source { MIDIPortConnectSource(inPort, s, UnsafeMutableRawPointer(bitPattern: UInt(s))) }   // which source: its ref
        }
    }

    // MARK: Output (real-time thread)

    /// Sends a batch from the engine. Each message becomes one MIDI 1.0 Universal MIDI Packet with its own timestamp.
    public func send(_ events: UnsafePointer<gs_midi>, count: Int) {
        let mode = monitor, all = previewNotes
        // the preview hears the music when its sound is on; what is played in, when monitored here (or, with the
        // sound on, monitored anywhere but off: then a hardware synth plays it already)
        var n = 0
        for i in 0..<count where n < 4096 {
            let heard = events[i].port == UInt8(GS_MONITOR_PORT) ? mode == .device || (all && mode != .off) : all
            if heard { previewBuf[n] = events[i]; n += 1 }
        }
        preview.push(previewBuf, count: n)
        if mode == .out { sendMonitor(events, count: count) }
        // A one-word packet takes 16 bytes of the list: 1,024 of them fit in 64 KB with room to spare.
        var packet = MIDIEventListInit(list, ._1_0)
        var inList = 0
        for i in 0..<count {
            if inList == 1024 {
                deliver()
                packet = MIDIEventListInit(list, ._1_0)
                inList = 0
            }
            let e = events[i]
            if e.port == UInt8(GS_MONITOR_PORT) { continue }       // monitoring goes its own way
            // message type 2 (MIDI 1.0 channel voice); system messages (clock, start, stop) are type 1
            let type: UInt32 = e.bytes.0 >= 0xF0 ? 0x1000_0000 : 0x2000_0000
            var w: UInt32 = type | UInt32(e.port & 15) << 24 | UInt32(e.bytes.0) << 16 | (e.len > 1 ? UInt32(e.bytes.1) << 8 : 0) | (e.len > 2 ? UInt32(e.bytes.2) : 0)
            packet = MIDIEventListAdd(list, listSize, packet, HostClock.ticks(fromNs: e.host_ns), 1, &w)
            inList += 1
        }
        if inList > 0 { deliver() }
    }

    /// What is played, sent out on group 1: to other apps and to the chosen destinations, but never back to a device
    /// notes came from (a synth with its own keyboard would sound twice, or feed back).
    private func sendMonitor(_ events: UnsafePointer<gs_midi>, count: Int) {
        var packet = MIDIEventListInit(monitorList, ._1_0)
        var inList = 0
        for i in 0..<count where inList < 1024 {
            let e = events[i]
            guard e.port == UInt8(GS_MONITOR_PORT), e.bytes.0 >= 0x80, e.bytes.0 < 0xF0 else { continue }
            var w: UInt32 = 0x2000_0000 | UInt32(e.bytes.0) << 16 | (e.len > 1 ? UInt32(e.bytes.1) << 8 : 0) | (e.len > 2 ? UInt32(e.bytes.2) : 0)
            packet = MIDIEventListAdd(monitorList, listSize, packet, HostClock.ticks(fromNs: e.host_ns), 1, &w)
            inList += 1
        }
        guard inList > 0 else { return }
        MIDIReceivedEventList(source, monitorList)
        os_unfair_lock_lock(destLock)
        for (k, d) in destinations.enumerated() where k >= destDevices.count || destDevices[k] == 0 || !playedOn.contains(destDevices[k]) {
            MIDISendEventList(outPort, d, monitorList)
        }
        os_unfair_lock_unlock(destLock)
    }

    private func deliver() {
        MIDIReceivedEventList(source, list)
        // a lock the interface holds only to swap an array: never for long
        os_unfair_lock_lock(destLock)
        for d in destinations { MIDISendEventList(outPort, d, list) }
        os_unfair_lock_unlock(destLock)
    }

    // MARK: Input (Core MIDI's thread)

    private func received(_ events: UnsafePointer<MIDIEventList>, from src: MIDIEndpointRef) {
        let dev = src == 0 ? 0 : Self.device(of: src)
        if dev != 0 {
            os_unfair_lock_lock(destLock)
            if !playedOn.contains(dev) { playedOn.insert(dev) }
            os_unfair_lock_unlock(destLock)
        }
        for p in events.unsafeSequence() {
            let ns = p.pointee.timeStamp == 0 ? HostClock.nowNs : HostClock.ns(fromTicks: p.pointee.timeStamp)
            let words = p.words()
            for w in words where w >> 28 == 1 {                // system: clock, Start, Continue, Stop, Song Position
                let status = UInt8((w >> 16) & 0xFF)
                note(status, ns, src)
                if status == 0xF8 || status == 0xFA || status == 0xFB || status == 0xFC { onInput?(ns, [status]) }
                else if status == 0xF2 { onInput?(ns, [status, UInt8((w >> 8) & 0x7F), UInt8(w & 0x7F)]) }   // Song Position
            }
            for w in words where w >> 28 == 2 {                // MIDI 1.0 channel voice
                let status = UInt8((w >> 16) & 0xFF), d1 = UInt8((w >> 8) & 0x7F), d2 = UInt8(w & 0x7F)
                let kind = status & 0xF0
                note(status, ns, src)
                onInput?(ns, kind == 0xC0 || kind == 0xD0 ? [status, d1] : [status, d1, d2])
            }
        }
    }

    // MARK: Helpers

    static func property(_ e: MIDIObjectRef, _ key: CFString) -> Int32 {
        var v: Int32 = 0
        MIDIObjectGetIntegerProperty(e, key, &v)
        return v
    }

    /// The device an endpoint belongs to (0 for a virtual endpoint, another app's).
    static func device(of e: MIDIEndpointRef) -> MIDIDeviceRef {
        var entity = MIDIEntityRef(), device = MIDIDeviceRef()
        guard MIDIEndpointGetEntity(e, &entity) == noErr, entity != 0, MIDIEntityGetDevice(entity, &device) == noErr else { return 0 }
        return device
    }

    static func displayName(_ e: MIDIObjectRef) -> String {
        var s: Unmanaged<CFString>?
        if MIDIObjectGetStringProperty(e, kMIDIPropertyDisplayName, &s) == noErr, let s { return s.takeRetainedValue() as String }
        return "MIDI \(e)"
    }
}

public enum MidiError: Error, CustomStringConvertible {
    case status(String, OSStatus)
    public var description: String {
        switch self { case let .status(what, s): return "Core MIDI: could not create the \(what) (\(s))" }
    }
}
