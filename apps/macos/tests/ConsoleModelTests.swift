import Foundation

private struct TestFailure: Error { let message: String }
private final class MemoryPreferences: PreferencesStore {
    private var values: [String: Any] = [:]
    func string(forKey key: String) -> String? { values[key] as? String }
    func object(forKey key: String) -> Any? { values[key] }
    func set(_ value: Any?, forKey key: String) { values[key] = value }
    func removeObject(forKey key: String) { values.removeValue(forKey: key) }
}
private func expect(_ condition: @autoclosure () -> Bool, _ message: String) throws {
    if !condition() { throw TestFailure(message: message) }
}

private func inventory(outputID: UInt32 = 148, uid: String = "interface-a", extraMIDI: Bool = false,
                       includeBroken: Bool = false) throws -> ConsoleInventory {
    let brokenOutput = includeBroken ? ",{\"id\":200,\"uid\":null,\"name\":null,\"alive\":null,\"output\":{\"channels\":null}}" : ""
    let brokenMIDI = includeBroken ? ",{\"unique_id\":null,\"display_name\":null,\"offline\":null}" : ""
    let secondMIDI = extraMIDI ? ",{\"unique_id\":23,\"display_name\":\"Second input\",\"offline\":false}" : ""
    let json = """
    {"audio":{"status":"\(includeBroken ? "partial" : "ok")","default_output_device_id":\(outputID),"devices":[
      {"id":\(outputID),"uid":"\(uid)","name":"Test interface","alive":true,"output":{"channels":2}}\(brokenOutput)]},
     "midi":{"status":"ok","sources":[{"unique_id":-42,"display_name":"Test keyboard","offline":false}\(secondMIDI)\(brokenMIDI)]}}
    """
    return try JSONDecoder().decode(ConsoleInventory.self, from: Data(json.utf8))
}

private func catalog() throws -> ParameterCatalog {
    let both: [ConsoleInstrument] = [.acid, .poly]
    return ParameterCatalog(schemaVersion: 2, instruments: [
        InstrumentDescriptor(id: .acid, name: "Acid", voices: 1),
        InstrumentDescriptor(id: .poly, name: "Poly", voices: 8)
    ], parameters: [
        ParameterDescriptor(id: 0, name: "Cutoff", unit: "Hz", minimum: 80, maximum: 8000, defaultValue: 800, logarithmic: true),
        ParameterDescriptor(id: 1, name: "Resonance", unit: "", minimum: 0, maximum: 0.6, defaultValue: 0.3),
        ParameterDescriptor(id: 2, name: "Envelope", unit: "", minimum: 0, maximum: 1, defaultValue: 0.5),
        ParameterDescriptor(id: 3, name: "Output", unit: "dB", minimum: -60, maximum: -6, defaultValue: -18),
        ParameterDescriptor(id: 4, name: "Waveform", unit: "", minimum: 0, maximum: 3, defaultValue: 0, choices: [
            ParameterChoice(value: 0, name: "Saw", instruments: both), ParameterChoice(value: 1, name: "Square", instruments: both),
            ParameterChoice(value: 2, name: "Triangle", instruments: [.poly]), ParameterChoice(value: 3, name: "Sine", instruments: [.poly])]),
        ParameterDescriptor(id: 5, name: "Attack", unit: "ms", minimum: 1, maximum: 3000, defaultValue: 10, logarithmic: true, instruments: [.poly]),
        ParameterDescriptor(id: 6, name: "Decay", unit: "ms", minimum: 5, maximum: 5000, defaultValue: 250, logarithmic: true, instruments: [.poly]),
        ParameterDescriptor(id: 7, name: "Sustain", unit: "", minimum: 0, maximum: 1, defaultValue: 0.7, instruments: [.poly]),
        ParameterDescriptor(id: 8, name: "Release", unit: "ms", minimum: 5, maximum: 8000, defaultValue: 500, logarithmic: true, instruments: [.poly]),
        ParameterDescriptor(id: 9, name: "Glide", unit: "ms", minimum: 0, maximum: 500, defaultValue: 5),
        ParameterDescriptor(id: 10, name: "Drive", unit: "", minimum: 0, maximum: 1, defaultValue: 0.08),
        ParameterDescriptor(id: 11, name: "Tune", unit: "st", minimum: -24, maximum: 24, defaultValue: 0)
    ])
}

@main
struct ConsoleModelTests {
    static func main() throws {
        var cases = 0
        func test(_ name: String, _ operation: () throws -> Void) throws {
            try operation()
            cases += 1
            print("PASS \(name)")
        }

        try test("controller telemetry keeps unknown CC distinct from zero and accepts older snapshots") {
            let readings: [String: Any] = [
                "keys": [["note": 60, "velocity": 93, "sustained": true]],
                "voices": [["note": 64, "releasing": true]], "bend": 8192,
                "cc": [0 as Any] + Array(repeating: NSNull() as Any, count: 127),
                "events": [["status": 144, "data1": 60, "data2": 0]], "evicted": 25
            ]
            func decode(_ payload: [String: Any]) throws -> VoiceSnapshot {
                let data = try JSONSerialization.data(withJSONObject: payload)
                return try JSONDecoder().decode(VoiceSnapshot.self, from: data)
            }
            let current = try decode(["controller": readings])
            guard let frame = current.controller else { throw TestFailure(message: "Lost controller snapshot") }
            try expect(frame.cc[0] == 0 && frame.cc[1] == nil && frame.bend == 8192, "Unknown and zero collapsed")
            try expect(frame.keys.first?.sustained == true && frame.voices.first?.releasing == true, "Lost note states")
            try expect(frame.events.first?.summary == "Note off  C4", "Zero velocity did not display as release")
            let bad = try decode(["controller": readings.merging(["cc": [128]]) { _, next in next }, "active_note": 42])
            let old = try decode(["held_keys": 3])
            try expect(bad.controller == nil && bad.activeNote == 42 && old.controller == nil && old.heldKeys == 3,
                       "Optional telemetry interfered with base status")
        }

        try test("the portable example loads from disk and round trips without sound or device fields") {
            let example = URL(fileURLWithPath: #filePath).deletingLastPathComponent()
                .appendingPathComponent("../../../examples/midi/three-knobs.mam-map.json")
            let map = try ConsoleDocumentFile.read(ConsoleControllerMap.self, from: example)
            try expect(map == ConsoleControllerMap(channel: 1, cutoffCC: 16, resonanceCC: 17, envelopeCC: 18), "Example routes changed")
            let file = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
            defer { try? FileManager.default.removeItem(at: file) }
            try ConsoleDocumentFile.write(map, to: file)
            let saved = try ConsoleDocumentFile.read(ConsoleControllerMap.self, from: file)
            let bytes = try Data(contentsOf: file)
            let fields = try JSONSerialization.jsonObject(with: bytes) as! [String: Any]
            try expect(saved == map && Set(fields.keys) == ["format", "version", "channel", "takeover", "bindings"], "Map export lost routes or added local fields")
            try expect((fields["bindings"] as? [[String: Int]]) == [["parameter_id": 0, "cc": 16], ["parameter_id": 1, "cc": 17], ["parameter_id": 2, "cc": 18]], "Noncanonical wire routes")
            try expect((try? JSONDecoder().decode(ConsolePreset.self, from: bytes)) == nil, "Map accepted as a sound preset")
            let invalid = ConsoleControllerMap(channel: 1, cutoffCC: 64)
            try expect((try? ConsoleDocumentFile.write(invalid, to: file)) == nil, "Invalid map replaced the existing file")
            let preserved = try Data(contentsOf: file)
            try expect(preserved == bytes, "Failed export damaged the previous map")
            var oversized = bytes
            oversized.append(Data(repeating: 32, count: 65_537 - bytes.count))
            try oversized.write(to: file)
            try expect((try? ConsoleDocumentFile.read(ConsoleControllerMap.self, from: file)) == nil, "Oversized valid JSON accepted")
        }
        try test("map decoder accepts permuted IDs and rejects conflicting or unsupported routes") {
            let valid = ConsoleControllerMap(channel: 16, cutoffCC: 0, resonanceCC: 119, envelopeCC: 63)
            let data = try JSONEncoder().encode(valid)
            var object = try JSONSerialization.jsonObject(with: data) as! [String: Any]
            let routes = object["bindings"] as! [[String: Int]]
            func decode(_ changes: [String: Any]) throws -> ConsoleControllerMap? {
                let changed = object.merging(changes) { _, new in new }
                let bytes = try JSONSerialization.data(withJSONObject: changed)
                return try? JSONDecoder().decode(ConsoleControllerMap.self, from: bytes)
            }
            object["bindings"] = Array(routes.reversed())
            let reordered = try decode([:])
            try expect(reordered == valid, "IDs interpreted by position")
            let invalid: [[String: Any]] = [
                ["format": "mam.sound"], ["version": 2], ["takeover": "pickup"], ["channel": 0], ["channel": 17],
                ["device_uid": "private"], ["bindings": Array(routes.dropLast())], ["bindings": routes + [routes[0]]],
                ["bindings": [routes[0], routes[0], routes[2]]], ["bindings": [routes[0], ["parameter_id": 1, "cc": 0], routes[2]]],
                ["bindings": [routes[0], ["parameter_id": 1, "cc": 64], routes[2]]],
                ["bindings": [routes[0], ["parameter_id": 3, "cc": 8], routes[2]]],
                ["bindings": [routes[0], ["parameter_id": 1, "cc": 4, "scale": 1], routes[2]]]
            ]
            for mutation in invalid {
                let result = try decode(mutation)
                try expect(result == nil, "Accepted invalid map: " + String(describing: mutation))
            }
            for cc in [-1, 64] + Array(120...128) {
                let invalidMap = ConsoleControllerMap(cutoffCC: cc)
                try expect((try? JSONEncoder().encode(invalidMap)) == nil, "Invalid edited map was exportable")
            }
        }
        try test("initial selection uses current default audio and sole MIDI input") {
            let devices = try inventory()
            var selected = DeviceSelection()
            selected.resolveInitialChoices(in: devices)
            try expect(selected.audioUID == "interface-a" && selected.midiID == -42, "Incorrect initial identities")
            try expect(selected.canStart(in: devices), "Valid explicit pair should be usable")
        }
        try test("stable UID resolves a changed transient numeric ID") {
            let selected = DeviceSelection(audioUID: "interface-a", midiID: -42)
            let refreshed = try inventory(outputID: 904)
            try expect(refreshed.output(for: selected.audioUID)?.id == 904, "Numeric ID was retained instead of resolving UID")
        }
        try test("saved missing output never falls back to system speakers") {
            var selected = DeviceSelection(audioUID: "missing-interface", midiID: -42)
            let devices = try inventory(uid: "speakers")
            selected.resolveInitialChoices(in: devices)
            try expect(selected.audioUID == "missing-interface", "Missing saved identity was replaced")
            try expect(!selected.canStart(in: devices), "Missing saved identity allowed playback")
        }
        try test("multiple MIDI inputs require explicit selection") {
            var selected = DeviceSelection()
            let devices = try inventory(extraMIDI: true)
            selected.resolveInitialChoices(in: devices)
            try expect(selected.midiID == nil && !selected.canStart(in: devices), "Ambiguous MIDI input guessed")
        }
        try test("partial discovery retains healthy devices and rejects unknown availability") {
            let devices = try inventory(includeBroken: true)
            try expect(devices.outputs.count == 1 && devices.inputs.count == 1, "Property failure hid valid devices")
            try expect(devices.hasServiceError, "Partial service status was lost")
            try expect(devices.output(for: "") == nil && devices.input(for: 0) == nil, "Unknown fields became usable")
            try expect(DeviceSelection(audioUID: "interface-a", midiID: -42).canStart(in: devices), "Unrelated partial property error disabled healthy endpoints")
        }
        try test("failed and unknown discovery services reject stale endpoint rows") {
            let original = try inventory()
            try expect(original.inputs.count == 1, "Fixture has no source")
            for status in ["error", "unrecognized"] {
                let json = """
                {"audio":{"status":"ok","devices":[]},"midi":{"status":"\(status)","sources":[{"unique_id":-42,"display_name":"Stale source","offline":false}],"errors":[{"operation":"MIDIClientCreate","os_status":-2}]}}
                """
                let devices = try JSONDecoder().decode(ConsoleInventory.self, from: Data(json.utf8))
                try expect(devices.inputs.isEmpty && !devices.midi.available, "Unusable service exposed stale input")
                try expect(devices.diagnosticSummary.contains("MIDIClientCreate failed: -2"), "Native error detail was lost")
            }
        }
        try test("preferences round trip signed MIDI ID and stable audio UID") {
            let preferences = ConsolePreferences(defaults: MemoryPreferences())
            let selected = DeviceSelection(audioUID: "test-interface", midiID: -2_107_076_898)
            preferences.save(selected)
            try expect(preferences.loadSelection() == selected, "Preferences changed signed MIDI ID or UID")
            preferences.save(DeviceSelection())
            try expect(preferences.loadSelection() == DeviceSelection(), "Cleared preferences remained")
        }
        try test("metadata validates before slider ranges are constructed") {
            let definitions = try catalog()
            try expect(definitions.valid, "Valid metadata rejected")
            let duplicate = ParameterCatalog(schemaVersion: 2, instruments: definitions.instruments, parameters: [definitions.parameters[0]] + Array(definitions.parameters.dropLast()))
            try expect(!duplicate.valid, "Duplicate parameter ID accepted")
            let invalid = ParameterDescriptor(id: 0, name: "Broken", unit: "Hz", minimum: 4, maximum: 1, defaultValue: 2)
            try expect(!invalid.valid, "Reversed range accepted")
        }
        try test("native catalog wire format decodes instrument capabilities and choices") {
            let fixture = try catalog()
            let parameters: [[String: Any]] = fixture.parameters.map { parameter in
                ["id": parameter.id, "name": parameter.name, "unit": parameter.unit,
                 "minimum": parameter.minimum, "maximum": parameter.maximum, "default_value": parameter.defaultValue,
                 "logarithmic": parameter.logarithmic ?? false,
                 "instruments": parameter.instruments.map(\.rawValue),
                 "choices": parameter.choices.map { ["value": $0.value, "name": $0.name, "instruments": $0.instruments.map(\.rawValue)] }]
            }
            let json: [String: Any] = ["schema_version": 2, "parameters": parameters,
                "instruments": [["id": 0, "name": "Acid", "voices": 1], ["id": 1, "name": "Poly", "voices": 8]]]
            let decoded = try JSONDecoder().decode(ParameterCatalog.self, from: JSONSerialization.data(withJSONObject: json))
            try expect(decoded.valid && decoded.parameters[4].choices(for: .acid).count == 2 && decoded.parameters[4].choices(for: .poly).count == 4, "Native metadata wire contract did not decode")
            try expect(!decoded.parameters[5].supports(.acid) && decoded.parameters[5].supports(.poly), "Envelope instrument support lost")
        }
        try test("cutoff slider has logarithmic range and exact endpoints") {
            let cutoff = try catalog().parameters[0]
            try expect(abs(cutoff.value(at: 0) - cutoff.minimum) < 0.01, "Minimum lost")
            try expect(abs(cutoff.value(at: 1) - cutoff.maximum) < 0.1, "Maximum lost")
            try expect(abs(cutoff.value(at: 0.5) - sqrt(cutoff.minimum * cutoff.maximum)) < 0.1, "Cutoff is not logarithmic")
        }
        try test("portable preset round trip validates metadata and controller safety") {
            let definitions = try catalog().parameters
            let values = definitions.prefix(4).map { ConsolePreset.Value(id: $0.id, value: $0.defaultValue) }
            let preset = ConsolePreset(schemaVersion: 1, channel: 1, cutoffCC: 70, resonanceCC: 71, envelopeCC: 21, parameters: values)
            let encoded = try JSONEncoder().encode(preset)
            let decoded = try JSONDecoder().decode(ConsolePreset.self, from: encoded)
            try expect(decoded.valid(for: definitions), "Valid preset rejected")
            try expect(!String(decoding: encoded, as: UTF8.self).contains("uid"), "Preset includes machine identity")
            let reserved = ConsolePreset(schemaVersion: 1, channel: 1, cutoffCC: 64, resonanceCC: 71, envelopeCC: 21, parameters: values)
            try expect(!reserved.valid(for: definitions), "Sustain route override accepted")
            let future = ConsolePreset(schemaVersion: 3, channel: 1, cutoffCC: 70, resonanceCC: 71, envelopeCC: 21, parameters: values)
            try expect(!future.valid(for: definitions), "Future preset version accepted")
            let invalidValues = [ConsolePreset.Value(id: 0, value: .infinity)] + Array(values.dropFirst())
            let invalid = ConsolePreset(schemaVersion: 1, channel: 1, cutoffCC: 70, resonanceCC: 71, envelopeCC: 21, parameters: invalidValues)
            try expect(!invalid.valid(for: definitions), "Nonfinite parameter accepted")
        }
        try test("legacy preset migrates to Acid and fills only new defaults") {
            let definitions = try catalog().parameters
            let legacy = ConsolePreset(schemaVersion: 1, channel: 2, cutoffCC: 74, resonanceCC: 71, envelopeCC: 1,
                parameters: [.init(id: 0, value: 1600), .init(id: 1, value: 0.4), .init(id: 2, value: 0.8), .init(id: 3, value: -24)])
            guard let migrated = legacy.migrated(for: definitions) else { throw TestFailure(message: "Legacy migration failed") }
            try expect(migrated.schemaVersion == 2 && migrated.instrument == .acid && migrated.parameters.count == 12, "Migration lost version, instrument or fields")
            try expect(migrated.parameters[0].value == 1600 && migrated.parameters[3].value == -24 && migrated.parameters[10].value == 0.08, "Migration changed old values or new defaults")
        }
        try test("factory sounds round trip and obey native instrument capabilities") {
            let definitions = try catalog().parameters
            for sound in FactorySound.allCases {
                guard let preset = sound.preset(using: definitions) else { throw TestFailure(message: "Factory sound invalid: " + sound.rawValue) }
                let decoded = try JSONDecoder().decode(ConsolePreset.self, from: JSONEncoder().encode(preset))
                try expect(decoded.valid(for: definitions) && decoded.schemaVersion == 2, "Factory sound failed round trip")
                try expect(decoded.parameters[3].value <= -18, "Factory sound exceeds conservative output gain")
            }
        }
        try test("v2 rejects duplicate missing unknown and unsupported values") {
            let definitions = try catalog().parameters
            let defaults = definitions.map { ConsolePreset.Value(id: $0.id, value: $0.defaultValue) }
            func valid(_ values: [ConsolePreset.Value], _ instrument: ConsoleInstrument? = .acid) -> Bool {
                ConsolePreset(schemaVersion: 2, instrument: instrument, channel: 1, cutoffCC: 74, resonanceCC: 71, envelopeCC: 1, parameters: values).valid(for: definitions)
            }
            try expect(!valid(defaults, nil), "Missing instrument accepted")
            try expect(!valid(Array(defaults.dropLast())), "Missing parameter accepted")
            try expect(!valid([defaults[0]] + Array(defaults.dropLast())), "Duplicate parameter accepted")
            try expect(!valid([.init(id: 100, value: 0)] + Array(defaults.dropFirst())), "Unknown parameter accepted")
            for wave: Float in [0.5, 2, 3] {
                var values = defaults; values[4] = .init(id: 4, value: wave)
                try expect(!valid(values), "Unsupported acid waveform accepted")
            }
            var values = defaults; values[5] = .init(id: 5, value: 11)
            try expect(!valid(values), "Inactive envelope value silently accepted")
            try expect(valid(values, .poly), "Poly envelope value rejected")
            values[4] = .init(id: 4, value: 0.5)
            try expect(!valid(values, .poly), "Fractional poly waveform accepted")
        }
        try test("preset decoder rejects unknown fields and missing v2 instrument") {
            let definitions = try catalog().parameters
            let preset = FactorySound.polyKeys.preset(using: definitions)!
            let data = try JSONEncoder().encode(preset)
            let original = try JSONSerialization.jsonObject(with: data) as! [String: Any]
            var cases: [[String: Any]] = []
            var unknown = original; unknown["audio_device"] = "forbidden"; cases.append(unknown)
            var missing = original; missing.removeValue(forKey: "instrument"); cases.append(missing)
            var invalid = original; invalid["instrument"] = 99; cases.append(invalid)
            var nested = original
            var values = nested["parameters"] as! [[String: Any]]
            values[0]["typo"] = 5; nested["parameters"] = values; cases.append(nested)
            for value in cases {
                do {
                    _ = try JSONDecoder().decode(ConsolePreset.self, from: JSONSerialization.data(withJSONObject: value))
                    throw TestFailure(message: "Malformed JSON preset accepted")
                } catch is DecodingError { }
            }
        }
        try test("poly telemetry exposes active voices and all applied targets") {
            let data = Data(#"{"instrument":1,"active_voices":8,"stolen_voices":3,"parameter_values":[800,0.3,0.5,-18,2,10,250,0.7,500,5,0.08,0]}"#.utf8)
            let voice = try JSONDecoder().decode(VoiceSnapshot.self, from: data)
            try expect(voice.instrument == .poly && voice.activeVoices == 8 && voice.stolenVoices == 3, "Voice identity/capacity telemetry lost")
            try expect(voice.value(for: 4) == 2 && voice.value(for: 8) == 500, "Extended applied targets lost")
        }
        try test("missing renderer snapshot is safe while session is preparing") {
            let json = #"{"state":"preparing","restart_allowed":true,"audio_started":false,"renderer":null}"#
            let value = try JSONDecoder().decode(EngineSnapshot.self, from: Data(json.utf8))
            try expect(value.state.active && !value.audioStarted && value.renderer.activeNote == -1, "Preparing state implied playback")
        }
        try test("unknown lifecycle state is rejected instead of enabling Start") {
            let json = #"{"state":"unknown","restart_allowed":true,"audio_started":false}"#
            do {
                _ = try JSONDecoder().decode(EngineSnapshot.self, from: Data(json.utf8))
                throw TestFailure(message: "Unknown state accepted")
            } catch is DecodingError { }
        }
        try test("console and core build identities retain their own revision and dirty state") {
            let data = Data(#"{"version":"0.1.0","git_revision":"abcdef1234567890","git_dirty":true,"git_tag":"preview","component":"core","build_type":"Debug"}"#.utf8)
            let core = try JSONDecoder().decode(BuildIdentity.self, from: data)
            try expect(core.label == "0.1.0 · Debug · abcdef123456 · preview · modified", "Build identity lost its compiled configuration, revision, tag or dirty state")
            let roundTrip = try JSONDecoder().decode(BuildIdentity.self, from: JSONEncoder().encode(core))
            try expect(roundTrip.gitRevision == core.gitRevision && roundTrip.component == "core" && roundTrip.buildType == "Debug", "Export changed compiled identity")
            try expect(BuildIdentity().label.contains("Unknown build") && BuildIdentity().label.contains("unverified"), "Missing build data claimed a known configuration or clean checkout")
        }
        try test("capture status and command receipts decode without implying recording input") {
            let json = #"{"state":"stopped","restart_allowed":true,"audio_started":true,"capture":{"frames":44100,"total_frames":88200,"sample_rate":44100,"dropped_frames":0,"faulted":false},"renderer":{"parameter_revisions":[9],"gui_parameter_values":[null]}}"#
            let state = try JSONDecoder().decode(EngineSnapshot.self, from: Data(json.utf8))
            try expect(state.capture.available && state.capture.seconds == 1 && state.capture.totalFrames == 88200, "Stopped history lost its frame/rate metadata")
            try expect(state.renderer.parameterRevisions == [9] && state.renderer.guiParameterValues[0] == nil, "Callback receipt/null GUI target lost")
        }
        try test("capture context preserves requested sound and pending controls") {
            let descriptors = try catalog().parameters
            guard let preset = FactorySound.polyKeys.preset(using: descriptors) else { throw TestFailure(message: "Factory fixture missing") }
            let request = CapturePreparationRequest(consoleBuild: BuildIdentity(), requestedPreset: preset, pendingTargets: [0: 2400])
            let object = try JSONSerialization.jsonObject(with: request.contextData()) as? [String: Any]
            try expect(object?["console_build"] != nil && object?["requested_preset_at_export"] != nil && object?["pending_control_targets_at_export"] != nil, "Capture context lost debugging state")
        }
        try test("live visualization decodes fixed waveform and spectrum dimensions") {
            let fixture = fixtureVisualization()
            let decoded = try JSONDecoder().decode(LiveVisualizationSnapshot.self, from: JSONEncoder().encode(fixture))
            try expect(decoded.valid && decoded.waveformLeft.count == 256 && decoded.bands.count == 20, "Signal contract was not preserved")
            try expect(decoded.waveformLeft[0].max == 0.25 && decoded.waveformRight[0].max == 0.125, "Physical stereo amplitudes were normalized")
            try expect(LiveVisualizationSnapshot.empty.valid && !LiveVisualizationSnapshot.empty.available, "Empty signal claimed audio data")
        }
        try test("live visualization rejects malformed shape nonfinite and impossible metadata") {
            let valid = fixtureVisualization()
            var bad = valid; bad.bands.removeLast(); try expect(!bad.valid, "Short spectrum accepted")
            bad = valid; bad.waveformRight.removeLast(); try expect(!bad.valid, "Short waveform accepted")
            bad = valid; bad.waveformLeft[0].min = 1; try expect(!bad.valid, "Reversed extrema accepted")
            bad = valid; bad.bands[0].dbfs = .nan; try expect(!bad.valid, "NaN level accepted")
            bad = valid; bad.bands[0].dbfs = 1; try expect(!bad.valid, "Out-of-scale level accepted")
            bad = valid; bad.resolutionHz = 1; try expect(!bad.valid, "Inconsistent FFT resolution accepted")
            bad = valid; bad.sampleRate = .infinity; try expect(!bad.valid, "Infinite rate accepted")
            bad = valid; bad.windowFrames = 9000; try expect(!bad.valid, "Oversized FFT input accepted")
            bad = valid; bad.fftSize = 8193; try expect(!bad.valid, "Invalid FFT dimension accepted")
            bad = valid; bad.endFrame = 1; try expect(!bad.valid, "Invalid frame range accepted")
            bad = valid; bad.available = false; try expect(!bad.valid, "Unavailable state carried data")
        }
        try test("live visualization retains Nyquist-limited unsupported bands explicitly") {
            var value = fixtureVisualization()
            value.sampleRate = 8000
            value.fftSize = 2048
            value.windowFrames = 2048
            value.resolutionHz = 8000.0 / 2048
            for index in value.bands.indices where value.bands[index].lowHz >= 4000 {
                value.bands[index].supported = false
                value.bands[index].dbfs = -90
            }
            try expect(value.valid && value.bands.contains(where: { !$0.supported }), "Low-rate signal lost nominal band layout")
            value.bands[19].supported = true
            try expect(!value.valid, "Band above Nyquist reported measurable energy")
        }
        try test("auto waveform zoom makes quiet output visible on its first frame without changing it") {
            var value = fixtureVisualization()
            let peak: Float = 0.0136341415
            value.waveformLeft = Array(repeating: WaveformColumn(min: -peak, max: peak), count: 256)
            value.waveformRight = value.waveformLeft
            let before = try JSONEncoder().encode(value)
            var scale = WaveformAutoScale()
            let first = scale.zoom(for: value)
            try expect(first > 58 && first < 60, "Quiet output did not receive useful first-frame magnification")
            try expect(abs(Double(peak) * first - 0.8) < 0.00001, "Quiet waveform remained at a nearly flat visible height")
            scale.observe(value)
            try expect(abs(scale.zoom(for: value) - first) < 0.00001, "Observation changed the initial scale unexpectedly")
            let after = try JSONEncoder().encode(value)
            let beforeObject = try JSONSerialization.jsonObject(with: before) as! NSDictionary
            let afterObject = try JSONSerialization.jsonObject(with: after) as! NSDictionary
            try expect(beforeObject == afterObject, "Display scaling modified waveform samples or spectrum measurements")
        }
        try test("auto waveform zoom remains bounded and holds through silence and tiny noise") {
            func signal(_ peak: Float, frame: UInt64) -> LiveVisualizationSnapshot {
                var value = fixtureVisualization(endFrame: frame)
                value.waveformLeft = Array(repeating: WaveformColumn(min: -peak, max: peak), count: 256)
                value.waveformRight = value.waveformLeft
                return value
            }
            var scale = WaveformAutoScale()
            try expect(scale.zoom(for: .empty) == 4, "Unavailable audio did not use the safe fallback")
            scale.observe(signal(0, frame: 8192))
            scale.observe(signal(0.000001, frame: 48000))
            try expect(scale.zoom(for: signal(0.000001, frame: 48000)) == 4, "Near-zero startup noise amplified itself")
            scale.observe(signal(0.0001, frame: 96000))
            let limited = scale.zoom(for: signal(0.0001, frame: 96000))
            try expect(limited == 256, "Quiet signal exceeded the display amplification bound")
            scale.observe(signal(0, frame: 144000))
            scale.observe(signal(0.000001, frame: 192000))
            try expect(scale.zoom(for: signal(0, frame: 192000)) == limited, "Silence or low noise pumped the scale")
            scale.observe(signal(2, frame: 240000))
            try expect(scale.zoom(for: signal(2, frame: 240000)) == 1, "Over-range audio bypassed the minimum scale")
        }
        try test("auto waveform zoom protects louder transients and releases gradually with audio time") {
            func signal(_ peak: Float, frame: UInt64) -> LiveVisualizationSnapshot {
                var value = fixtureVisualization(endFrame: frame)
                value.waveformLeft = Array(repeating: WaveformColumn(min: -peak, max: peak), count: 256)
                value.waveformRight = value.waveformLeft
                return value
            }
            var scale = WaveformAutoScale()
            scale.observe(signal(0.01, frame: 48000))
            let loud = signal(0.5, frame: 51200)
            try expect(abs(scale.zoom(for: loud) - 1.6) < 0.00001, "First louder frame clipped before its observation")
            scale.observe(loud)
            var quiet = signal(0.05, frame: 54400)
            scale.observe(quiet)
            let early = scale.zoom(for: quiet)
            try expect(early > 1.6 && early < 3, "A small amplitude dip instantly enlarged the waveform")
            // Re-observing the same frame must not release by wall-clock ticks.
            for _ in 0..<100 { scale.observe(quiet) }
            try expect(abs(scale.zoom(for: quiet) - early) < 0.00001, "A frozen frame changed its own scale")
            quiet.endFrame = 99200
            scale.observe(quiet)
            let afterOneSecond = scale.zoom(for: quiet)
            try expect(afterOneSecond > 10 && afterOneSecond < 11, "Scale did not release smoothly over one second of audio")
        }
        try test("auto waveform zoom resets on a new session cursor or sample rate") {
            func signal(_ peak: Float, frame: UInt64, rate: Double = 48000) -> LiveVisualizationSnapshot {
                var value = fixtureVisualization(endFrame: frame)
                value.sampleRate = rate
                value.resolutionHz = rate / Double(value.fftSize)
                value.waveformLeft = Array(repeating: WaveformColumn(min: -peak, max: peak), count: 256)
                value.waveformRight = value.waveformLeft
                return value
            }
            var scale = WaveformAutoScale()
            scale.observe(signal(0.5, frame: 480000))
            let restarted = signal(0.01, frame: 8192)
            try expect(abs(scale.zoom(for: restarted) - 80) < 0.001, "New-session first frame inherited the previous loud signal scale")
            scale.observe(restarted)
            let changedRate = signal(0.02, frame: 96000, rate: 96000)
            try expect(abs(scale.zoom(for: changedRate) - 40) < 0.001, "Changed sample rate retained old release timing")
            scale.observe(changedRate)
            scale.observe(.empty)
            try expect(scale.zoom(for: .empty) == 4, "Cleared session retained its prior scale")
        }
        print("\(cases) device-free console model cases passed")
    }
}
