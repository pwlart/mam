import Foundation

struct AudioOutput: Decodable, Identifiable, Sendable {
    struct Layout: Decodable, Sendable {
        let channels: Int
        enum CodingKeys: String, CodingKey { case channels }
        init(channels: Int) { self.channels = channels }
        init(from decoder: Decoder) throws {
            let box = try decoder.container(keyedBy: CodingKeys.self)
            channels = try box.decodeIfPresent(Int.self, forKey: .channels) ?? 0
        }
    }
    let id: UInt32
    let uid: String
    let name: String
    let alive: Bool
    let output: Layout
    var usable: Bool { alive && output.channels >= 2 && id != 0 && !uid.isEmpty }
    enum CodingKeys: String, CodingKey { case id, uid, name, alive, output }
    init(from decoder: Decoder) throws {
        let box = try decoder.container(keyedBy: CodingKeys.self)
        id = try box.decodeIfPresent(UInt32.self, forKey: .id) ?? 0
        uid = try box.decodeIfPresent(String.self, forKey: .uid) ?? ""
        name = try box.decodeIfPresent(String.self, forKey: .name) ?? "Unavailable output"
        alive = try box.decodeIfPresent(Bool.self, forKey: .alive) ?? false
        output = try box.decodeIfPresent(Layout.self, forKey: .output) ?? Layout(channels: 0)
    }
}

struct MIDIInput: Decodable, Identifiable, Sendable {
    let uniqueID: Int32
    let displayName: String
    let offline: Bool
    var id: Int32 { uniqueID }
    var usable: Bool { !offline && uniqueID != 0 }
    enum CodingKeys: String, CodingKey {
        case uniqueID = "unique_id", displayName = "display_name", offline
    }
    init(from decoder: Decoder) throws {
        let box = try decoder.container(keyedBy: CodingKeys.self)
        uniqueID = try box.decodeIfPresent(Int32.self, forKey: .uniqueID) ?? 0
        displayName = try box.decodeIfPresent(String.self, forKey: .displayName) ?? "Unavailable MIDI input"
        offline = try box.decodeIfPresent(Bool.self, forKey: .offline) ?? true
    }
}

struct ConsoleInventory: Decodable, Sendable {
    struct Issue: Decodable, Sendable {
        let operation: String?
        let osStatus: Int32?
        let reason: String?
        enum CodingKeys: String, CodingKey { case operation, reason, osStatus = "os_status" }
        var detail: String {
            let name = operation ?? "Discovery"
            if let osStatus { return "\(name) failed: \(String(osStatus))" }
            if let reason, !reason.isEmpty { return "\(name): \(reason)" }
            return name
        }
    }
    struct Audio: Decodable, Sendable {
        let devices: [AudioOutput]
        let defaultOutputDeviceID: UInt32?
        let status: String
        let errors: [Issue]
        var available: Bool { status == "ok" || status == "partial" }
        enum CodingKeys: String, CodingKey {
            case devices, status, errors, defaultOutputDeviceID = "default_output_device_id"
        }
        init(from decoder: Decoder) throws {
            let box = try decoder.container(keyedBy: CodingKeys.self)
            devices = try box.decodeIfPresent([AudioOutput].self, forKey: .devices) ?? []
            defaultOutputDeviceID = try box.decodeIfPresent(UInt32.self, forKey: .defaultOutputDeviceID)
            status = try box.decodeIfPresent(String.self, forKey: .status) ?? "error"
            errors = try box.decodeIfPresent([Issue].self, forKey: .errors) ?? []
        }
    }
    struct MIDI: Decodable, Sendable {
        let sources: [MIDIInput]
        let status: String
        let errors: [Issue]
        var available: Bool { status == "ok" || status == "partial" }
        enum CodingKeys: String, CodingKey { case sources, status, errors }
        init(from decoder: Decoder) throws {
            let box = try decoder.container(keyedBy: CodingKeys.self)
            sources = try box.decodeIfPresent([MIDIInput].self, forKey: .sources) ?? []
            status = try box.decodeIfPresent(String.self, forKey: .status) ?? "error"
            errors = try box.decodeIfPresent([Issue].self, forKey: .errors) ?? []
        }
    }
    let audio: Audio
    let midi: MIDI
    // Partial property failures may leave healthy endpoints. A failed or
    // unknown service status never authorizes cached rows to start playback.
    var outputs: [AudioOutput] { audio.available ? audio.devices.filter(\.usable) : [] }
    var inputs: [MIDIInput] { midi.available ? midi.sources.filter(\.usable) : [] }
    var hasServiceError: Bool { audio.status != "ok" || midi.status != "ok" }
    var diagnosticSummary: String {
        var lines: [String] = []
        if audio.status != "ok" {
            lines.append(audio.available ? "Some audio properties are unavailable." : "Audio service unavailable.")
            lines.append(contentsOf: audio.errors.prefix(3).map(\.detail))
        }
        if midi.status != "ok" {
            lines.append(midi.available ? "Some MIDI properties are unavailable." : "MIDI service unavailable.")
            lines.append(contentsOf: midi.errors.prefix(3).map(\.detail))
        }
        return lines.joined(separator: "\n")
    }

    func output(for uid: String?) -> AudioOutput? {
        let matches = outputs.filter { $0.uid == uid }
        return matches.count == 1 ? matches[0] : nil
    }
    func input(for id: Int32?) -> MIDIInput? {
        let matches = inputs.filter { $0.uniqueID == id }
        return matches.count == 1 ? matches[0] : nil
    }
}

// Persist identity, never the transient CoreAudio numeric ID. A saved missing
// identity is retained so reconnecting cannot silently route to other speakers.
struct DeviceSelection: Equatable, Sendable {
    var audioUID: String?
    var midiID: Int32?

    mutating func resolveInitialChoices(in inventory: ConsoleInventory) {
        if audioUID == nil {
            let defaults = inventory.outputs.filter { $0.id == inventory.audio.defaultOutputDeviceID }
            if defaults.count == 1 { audioUID = defaults[0].uid }
            else if inventory.outputs.count == 1 { audioUID = inventory.outputs[0].uid }
        }
        // CoreMIDI has no default input. Multiple sources need an explicit choice.
        if midiID == nil && inventory.inputs.count == 1 { midiID = inventory.inputs[0].uniqueID }
    }
    func canStart(in inventory: ConsoleInventory) -> Bool {
        inventory.output(for: audioUID) != nil && inventory.input(for: midiID) != nil
    }
}

enum SessionState: String, Decodable, Sendable {
    case idle, preparing, running, stopping, stopped, failed
    var active: Bool { self == .preparing || self == .running || self == .stopping }
    var label: String { rawValue.capitalized }
}

struct VoiceSnapshot: Decodable, Sendable {
    var activeNote = -1
    var heldKeys = 0
    var sustainedKeys = 0
    var sustain = false
    var messages: UInt64 = 0
    var notesStarted: UInt64 = 0
    var meterLeft: Float = 0
    var meterRight: Float = 0
    var peak: Float = 0
    var faults: UInt64 = 0
    var droppedMessages: UInt64 = 0
    var droppedInputChunks: UInt64 = 0
    var cutoffHz: Float?
    var resonance: Float?
    var envelopeMod: Float?
    var gainDb: Float?
    enum CodingKeys: String, CodingKey {
        case activeNote = "active_note", heldKeys = "held_keys", sustainedKeys = "sustained_keys"
        case sustain, messages, notesStarted = "notes_started", peak, faults
        case meterLeft = "meter_left", meterRight = "meter_right"
        case droppedMessages = "dropped_messages", droppedInputChunks = "dropped_input_chunks"
        case cutoffHz = "cutoff_hz", resonance, envelopeMod = "envelope_mod", gainDb = "gain_db"
    }
    init() {}
    init(from decoder: Decoder) throws {
        let box = try decoder.container(keyedBy: CodingKeys.self)
        activeNote = try box.decodeIfPresent(Int.self, forKey: .activeNote) ?? -1
        heldKeys = try box.decodeIfPresent(Int.self, forKey: .heldKeys) ?? 0
        sustainedKeys = try box.decodeIfPresent(Int.self, forKey: .sustainedKeys) ?? 0
        sustain = try box.decodeIfPresent(Bool.self, forKey: .sustain) ?? false
        messages = try box.decodeIfPresent(UInt64.self, forKey: .messages) ?? 0
        notesStarted = try box.decodeIfPresent(UInt64.self, forKey: .notesStarted) ?? 0
        meterLeft = try box.decodeIfPresent(Float.self, forKey: .meterLeft) ?? 0
        meterRight = try box.decodeIfPresent(Float.self, forKey: .meterRight) ?? 0
        peak = try box.decodeIfPresent(Float.self, forKey: .peak) ?? 0
        faults = try box.decodeIfPresent(UInt64.self, forKey: .faults) ?? 0
        droppedMessages = try box.decodeIfPresent(UInt64.self, forKey: .droppedMessages) ?? 0
        droppedInputChunks = try box.decodeIfPresent(UInt64.self, forKey: .droppedInputChunks) ?? 0
        cutoffHz = try box.decodeIfPresent(Float.self, forKey: .cutoffHz)
        resonance = try box.decodeIfPresent(Float.self, forKey: .resonance)
        envelopeMod = try box.decodeIfPresent(Float.self, forKey: .envelopeMod)
        gainDb = try box.decodeIfPresent(Float.self, forKey: .gainDb)
    }
    func value(for id: Int) -> Float? {
        switch id { case 0: cutoffHz; case 1: resonance; case 2: envelopeMod; case 3: gainDb; default: nil }
    }
}

struct EngineSnapshot: Decodable, Sendable {
    var state: SessionState = .idle
    var error = ""
    var reason = ""
    var restartAllowed = true
    var audioStarted = false
    var sampleRateHz: Double = 0
    var bufferFrames: UInt32 = 0
    var renderer = VoiceSnapshot()
    enum CodingKeys: String, CodingKey {
        case state, error, reason, renderer, restartAllowed = "restart_allowed"
        case audioStarted = "audio_started", sampleRateHz = "sample_rate_hz", bufferFrames = "buffer_frames"
    }
    init() {}
    init(from decoder: Decoder) throws {
        let box = try decoder.container(keyedBy: CodingKeys.self)
        state = try box.decode(SessionState.self, forKey: .state)
        restartAllowed = try box.decode(Bool.self, forKey: .restartAllowed)
        audioStarted = try box.decode(Bool.self, forKey: .audioStarted)
        error = try box.decodeIfPresent(String.self, forKey: .error) ?? ""
        reason = try box.decodeIfPresent(String.self, forKey: .reason) ?? ""
        sampleRateHz = try box.decodeIfPresent(Double.self, forKey: .sampleRateHz) ?? 0
        bufferFrames = try box.decodeIfPresent(UInt32.self, forKey: .bufferFrames) ?? 0
        renderer = try box.decodeIfPresent(VoiceSnapshot.self, forKey: .renderer) ?? VoiceSnapshot()
    }
}

struct ParameterDescriptor: Decodable, Identifiable, Sendable {
    let id: Int
    let name: String
    let unit: String
    let minimum: Float
    let maximum: Float
    let defaultValue: Float
    var logarithmic: Bool? = nil
    enum CodingKeys: String, CodingKey {
        case id, name, unit, minimum, maximum, logarithmic, defaultValue = "default_value"
    }
    var valid: Bool {
        minimum.isFinite && maximum.isFinite && defaultValue.isFinite && minimum < maximum &&
        (minimum...maximum).contains(defaultValue) && !name.isEmpty
    }
    func normalized(_ value: Float) -> Double {
        if logarithmic == true && minimum > 0 {
            return Double(log(max(minimum, value) / minimum) / log(maximum / minimum))
        }
        return Double((value - minimum) / (maximum - minimum))
    }
    func value(at normalized: Double) -> Float {
        let amount = Float(min(1, max(0, normalized)))
        if logarithmic == true && minimum > 0 { return minimum * pow(maximum / minimum, amount) }
        return minimum + amount * (maximum - minimum)
    }
    func formatted(_ value: Float) -> String {
        if unit == "Hz" { return value >= 1000 ? String(format: "%.2f kHz", value / 1000) : String(format: "%.0f Hz", value) }
        if unit == "dB" { return String(format: "%.1f dB", value) }
        return String(format: "%.2f%@", value, unit.isEmpty ? "" : " " + unit)
    }
}

struct ParameterCatalog: Decodable, Sendable {
    let parameters: [ParameterDescriptor]
    var valid: Bool {
        parameters.count == 4 && Set(parameters.map(\.id)) == Set(0...3) && parameters.allSatisfy(\.valid)
    }
}

protocol PreferencesStore {
    func string(forKey key: String) -> String?
    func object(forKey key: String) -> Any?
    func set(_ value: Any?, forKey key: String)
    func removeObject(forKey key: String)
}
extension UserDefaults: PreferencesStore {}

struct ConsolePreferences {
    let defaults: any PreferencesStore
    private let audioKey = "console.audioUID"
    private let midiKey = "console.midiUniqueID"
    func loadSelection() -> DeviceSelection {
        let audio = defaults.string(forKey: audioKey).flatMap { $0.isEmpty ? nil : $0 }
        let midi = (defaults.object(forKey: midiKey) as? NSNumber).flatMap { Int32(exactly: $0.int64Value) }
        return DeviceSelection(audioUID: audio, midiID: midi == 0 ? nil : midi)
    }
    func save(_ selection: DeviceSelection) {
        if let value = selection.audioUID { defaults.set(value, forKey: audioKey) }
        else { defaults.removeObject(forKey: audioKey) }
        if let value = selection.midiID { defaults.set(Int(value), forKey: midiKey) }
        else { defaults.removeObject(forKey: midiKey) }
    }
}

// Presets are portable sound/control choices. They contain no device identities,
// recording paths or other machine state. Validation uses engine-owned metadata.
struct ConsolePreset: Codable, Sendable {
    struct Value: Codable, Sendable { let id: Int; let value: Float }
    let schemaVersion: Int
    let channel: Int
    let cutoffCC: Int
    let resonanceCC: Int
    let envelopeCC: Int
    let parameters: [Value]
    enum CodingKeys: String, CodingKey {
        case schemaVersion = "schema_version", channel, cutoffCC = "cutoff_cc"
        case resonanceCC = "resonance_cc", envelopeCC = "envelope_cc", parameters
    }
    func valid(for definitions: [ParameterDescriptor]) -> Bool {
        guard schemaVersion == 1, (1...16).contains(channel), definitions.count == 4,
              parameters.count == definitions.count,
              Set(parameters.map(\.id)) == Set(definitions.map(\.id)) else { return false }
        let controllers = [cutoffCC, resonanceCC, envelopeCC]
        guard controllers.allSatisfy({ (0..<120).contains($0) && $0 != 64 }), Set(controllers).count == 3 else { return false }
        return parameters.allSatisfy { parameter in
            guard let definition = definitions.first(where: { $0.id == parameter.id }), definition.valid else { return false }
            return parameter.value.isFinite && (definition.minimum...definition.maximum).contains(parameter.value)
        }
    }
}
