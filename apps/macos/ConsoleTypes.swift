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
    var controller: ControllerReadings?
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
    var instrument: ConsoleInstrument = .acid
    var activeVoices = 0
    var stolenVoices: UInt64 = 0
    var parameterValues: [Float] = []
    var guiParameterValues: [Float?] = []
    var parameterRevisions: [UInt32] = []
    enum CodingKeys: String, CodingKey {
        case activeNote = "active_note", heldKeys = "held_keys", sustainedKeys = "sustained_keys"
        case controller, sustain, messages, notesStarted = "notes_started", peak, faults
        case meterLeft = "meter_left", meterRight = "meter_right"
        case droppedMessages = "dropped_messages", droppedInputChunks = "dropped_input_chunks"
        case cutoffHz = "cutoff_hz", resonance, envelopeMod = "envelope_mod", gainDb = "gain_db"
        case instrument, activeVoices = "active_voices", stolenVoices = "stolen_voices", parameterValues = "parameter_values"
        case guiParameterValues = "gui_parameter_values"
        case parameterRevisions = "parameter_revisions"
    }
    init() {}
    init(from decoder: Decoder) throws {
        let box = try decoder.container(keyedBy: CodingKeys.self)
        // Older cores omit this optional display extension. A bad observation
        // must not prevent Start/Stop state or control receipts from decoding.
        if let observed = try? box.decode(ControllerReadings.self, forKey: .controller), observed.valid {
            controller = observed
        }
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
        instrument = try box.decodeIfPresent(ConsoleInstrument.self, forKey: .instrument) ?? .acid
        activeVoices = try box.decodeIfPresent(Int.self, forKey: .activeVoices) ?? 0
        stolenVoices = try box.decodeIfPresent(UInt64.self, forKey: .stolenVoices) ?? 0
        parameterValues = try box.decodeIfPresent([Float].self, forKey: .parameterValues) ?? []
        guiParameterValues = try box.decodeIfPresent([Float?].self, forKey: .guiParameterValues) ?? []
        parameterRevisions = try box.decodeIfPresent([UInt32].self, forKey: .parameterRevisions) ?? []
    }
    func value(for id: Int) -> Float? {
        if parameterValues.count == 12, parameterValues.indices.contains(id) { return parameterValues[id] }
        return switch id { case 0: cutoffHz; case 1: resonance; case 2: envelopeMod; case 3: gainDb; default: nil }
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
    var capture = CaptureStatus()
    enum CodingKeys: String, CodingKey {
        case state, error, reason, renderer, capture, restartAllowed = "restart_allowed"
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
        capture = try box.decodeIfPresent(CaptureStatus.self, forKey: .capture) ?? CaptureStatus()
    }
}

enum ConsoleInstrument: Int, Codable, CaseIterable, Identifiable, Sendable {
    case acid = 0, poly = 1
    var id: Int { rawValue }
}

struct InstrumentDescriptor: Decodable, Identifiable, Sendable {
    let id: ConsoleInstrument
    let name: String
    let voices: Int
}

struct ParameterChoice: Decodable, Identifiable, Sendable {
    let value: Float
    let name: String
    let instruments: [ConsoleInstrument]
    var id: Float { value }
}

struct ParameterDescriptor: Decodable, Identifiable, Sendable {
    let id: Int
    let name: String
    let unit: String
    let minimum: Float
    let maximum: Float
    let defaultValue: Float
    var logarithmic: Bool? = nil
    var instruments: [ConsoleInstrument] = [.acid, .poly]
    var choices: [ParameterChoice] = []
    enum CodingKeys: String, CodingKey {
        case id, name, unit, minimum, maximum, logarithmic, instruments, choices, defaultValue = "default_value"
    }
    var valid: Bool {
        guard minimum.isFinite && maximum.isFinite && defaultValue.isFinite && minimum < maximum &&
              (minimum...maximum).contains(defaultValue) && !name.isEmpty &&
              !instruments.isEmpty && Set(instruments).count == instruments.count &&
              Set(choices.map(\.value)).count == choices.count else { return false }
        return choices.allSatisfy {
            $0.value.isFinite && (minimum...maximum).contains($0.value) && !$0.name.isEmpty &&
            !$0.instruments.isEmpty && Set($0.instruments).count == $0.instruments.count &&
            Set($0.instruments).isSubset(of: Set(instruments))
        } && instruments.allSatisfy { accepts(defaultValue, for: $0) }
    }
    func supports(_ instrument: ConsoleInstrument) -> Bool { instruments.contains(instrument) }
    func choices(for instrument: ConsoleInstrument) -> [ParameterChoice] { choices.filter { $0.instruments.contains(instrument) } }
    func accepts(_ value: Float, for instrument: ConsoleInstrument) -> Bool {
        guard value.isFinite, (minimum...maximum).contains(value), supports(instrument) else { return false }
        return choices.isEmpty || choices(for: instrument).contains { $0.value == value }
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
        if let choice = choices.first(where: { $0.value == value }) { return choice.name }
        if unit == "Hz" { return value >= 1000 ? String(format: "%.2f kHz", value / 1000) : String(format: "%.0f Hz", value) }
        if unit == "ms" { return value >= 1000 ? String(format: "%.2f s", value / 1000) : String(format: "%.0f ms", value) }
        if unit == "dB" { return String(format: "%.1f dB", value) }
        return String(format: "%.2f%@", value, unit.isEmpty ? "" : " " + unit)
    }
}

struct ParameterCatalog: Decodable, Sendable {
    let schemaVersion: Int
    let instruments: [InstrumentDescriptor]
    let parameters: [ParameterDescriptor]
    var coreBuild: BuildIdentity? = nil
    enum CodingKeys: String, CodingKey { case schemaVersion = "schema_version", instruments, parameters, coreBuild = "core_build" }
    var valid: Bool {
        schemaVersion == 2 && instruments.count == 2 && Set(instruments.map(\.id)) == Set(ConsoleInstrument.allCases) &&
        instruments.allSatisfy { !$0.name.isEmpty && $0.voices > 0 && $0.voices <= 128 } &&
        parameters.count == 12 && Set(parameters.map(\.id)) == Set(0..<12) && parameters.allSatisfy(\.valid)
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

// Presets contain sound/control choices, never devices, paths or media. Version
// 1 migrates explicitly to Acid with the engine's current defaults for new fields.
// Version 2 carries an instrument and all parameters, including default-only
// inactive parameters. Unknown JSON fields fail instead of silently losing data.
private struct AnyPresetKey: CodingKey {
    let stringValue: String
    var intValue: Int? { nil }
    init?(stringValue: String) { self.stringValue = stringValue }
    init?(intValue: Int) { return nil }
}

private func rejectUnknownPresetKeys(_ decoder: Decoder, allowed: Set<String>) throws {
    let box = try decoder.container(keyedBy: AnyPresetKey.self)
    if let unknown = box.allKeys.first(where: { !allowed.contains($0.stringValue) }) {
        throw DecodingError.dataCorrupted(.init(codingPath: decoder.codingPath,
            debugDescription: "Unknown preset field: " + unknown.stringValue))
    }
}

struct ConsolePreset: Codable, Sendable {
    struct Value: Codable, Sendable {
        let id: Int
        let value: Float
        enum CodingKeys: String, CodingKey { case id, value }
        init(id: Int, value: Float) { self.id = id; self.value = value }
        init(from decoder: Decoder) throws {
            try rejectUnknownPresetKeys(decoder, allowed: ["id", "value"])
            let box = try decoder.container(keyedBy: CodingKeys.self)
            id = try box.decode(Int.self, forKey: .id)
            value = try box.decode(Float.self, forKey: .value)
        }
    }
    let schemaVersion: Int
    let instrument: ConsoleInstrument?
    let channel: Int
    let cutoffCC: Int
    let resonanceCC: Int
    let envelopeCC: Int
    let parameters: [Value]
    enum CodingKeys: String, CodingKey {
        case schemaVersion = "schema_version", instrument, channel, cutoffCC = "cutoff_cc"
        case resonanceCC = "resonance_cc", envelopeCC = "envelope_cc", parameters
    }
    init(schemaVersion: Int, instrument: ConsoleInstrument? = nil, channel: Int,
         cutoffCC: Int, resonanceCC: Int, envelopeCC: Int, parameters: [Value]) {
        self.schemaVersion = schemaVersion; self.instrument = instrument; self.channel = channel
        self.cutoffCC = cutoffCC; self.resonanceCC = resonanceCC; self.envelopeCC = envelopeCC
        self.parameters = parameters
    }
    init(from decoder: Decoder) throws {
        let box = try decoder.container(keyedBy: CodingKeys.self)
        schemaVersion = try box.decode(Int.self, forKey: .schemaVersion)
        var allowed: Set<String> = ["schema_version", "channel", "cutoff_cc", "resonance_cc", "envelope_cc", "parameters"]
        if schemaVersion == 2 { allowed.insert("instrument") }
        try rejectUnknownPresetKeys(decoder, allowed: allowed)
        if schemaVersion == 2 { instrument = try box.decode(ConsoleInstrument.self, forKey: .instrument) }
        else { instrument = nil }
        channel = try box.decode(Int.self, forKey: .channel)
        cutoffCC = try box.decode(Int.self, forKey: .cutoffCC)
        resonanceCC = try box.decode(Int.self, forKey: .resonanceCC)
        envelopeCC = try box.decode(Int.self, forKey: .envelopeCC)
        parameters = try box.decode([Value].self, forKey: .parameters)
    }
    func migrated(for definitions: [ParameterDescriptor]) -> ConsolePreset? {
        guard definitions.count == 12, Set(definitions.map(\.id)) == Set(0..<12), definitions.allSatisfy(\.valid),
              (1...16).contains(channel) else { return nil }
        let controllers = [cutoffCC, resonanceCC, envelopeCC]
        guard controllers.allSatisfy({ (0..<120).contains($0) && $0 != 64 }), Set(controllers).count == 3 else { return nil }
        let selected: ConsoleInstrument
        let expectedIDs: Set<Int>
        if schemaVersion == 1 && instrument == nil { selected = .acid; expectedIDs = Set(0...3) }
        else if schemaVersion == 2, let instrument { selected = instrument; expectedIDs = Set(0..<12) }
        else { return nil }
        guard parameters.count == expectedIDs.count, Set(parameters.map(\.id)) == expectedIDs else { return nil }
        for parameter in parameters {
            guard let definition = definitions.first(where: { $0.id == parameter.id }) else { return nil }
            if definition.supports(selected) {
                guard definition.accepts(parameter.value, for: selected) else { return nil }
            } else if parameter.value != definition.defaultValue { return nil }
        }
        let supplied = Dictionary(uniqueKeysWithValues: parameters.map { ($0.id, $0.value) })
        return ConsolePreset(schemaVersion: 2, instrument: selected, channel: channel, cutoffCC: cutoffCC,
            resonanceCC: resonanceCC, envelopeCC: envelopeCC,
            parameters: definitions.sorted { $0.id < $1.id }.map { Value(id: $0.id, value: supplied[$0.id] ?? $0.defaultValue) })
    }
    func valid(for definitions: [ParameterDescriptor]) -> Bool { migrated(for: definitions) != nil }
}

enum FactorySound: String, CaseIterable, Identifiable {
    case acidClassic = "Acid Classic", acidSquare = "Acid Square"
    case polyKeys = "Poly Keys", polyPad = "Poly Pad", polyPluck = "Poly Pluck"
    var id: String { rawValue }
    func preset(using definitions: [ParameterDescriptor]) -> ConsolePreset? {
        let instrument: ConsoleInstrument
        let overrides: [Int: Float]
        switch self {
        case .acidClassic: instrument = .acid; overrides = [:]
        case .acidSquare: instrument = .acid; overrides = [0: 1100, 1: 0.42, 2: 0.65, 4: 1, 9: 30, 10: 0.2]
        case .polyKeys: instrument = .poly; overrides = [0: 3200, 1: 0.15, 2: 0.25, 3: -22, 4: 2, 5: 5, 6: 350, 7: 0.65, 8: 300, 9: 0, 10: 0.05]
        case .polyPad: instrument = .poly; overrides = [0: 1400, 1: 0.18, 2: 0.35, 3: -22, 5: 350, 6: 1000, 7: 0.72, 8: 1600, 9: 35, 10: 0.05]
        case .polyPluck: instrument = .poly; overrides = [0: 2200, 1: 0.22, 2: 0.85, 3: -24, 4: 1, 5: 3, 6: 350, 7: 0.1, 8: 200, 9: 0, 10: 0.12]
        }
        let preset = ConsolePreset(schemaVersion: 2, instrument: instrument, channel: 1, cutoffCC: 74,
            resonanceCC: 71, envelopeCC: 1,
            parameters: definitions.map { .init(id: $0.id, value: overrides[$0.id] ?? $0.defaultValue) })
        return preset.valid(for: definitions) ? preset : nil
    }
}
