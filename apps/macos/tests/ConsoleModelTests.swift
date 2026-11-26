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
    let json = """
    {"parameters":[
      {"id":0,"name":"Cutoff","unit":"Hz","minimum":80,"maximum":12000,"default_value":800,"logarithmic":true},
      {"id":1,"name":"Resonance","unit":"","minimum":0,"maximum":0.95,"default_value":0.3},
      {"id":2,"name":"Envelope","unit":"","minimum":0,"maximum":1,"default_value":0.5},
      {"id":3,"name":"Gain","unit":"dB","minimum":-60,"maximum":-6,"default_value":-18}]}
    """
    return try JSONDecoder().decode(ParameterCatalog.self, from: Data(json.utf8))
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
            let duplicate = ParameterCatalog(parameters: [definitions.parameters[0], definitions.parameters[0], definitions.parameters[2], definitions.parameters[3]])
            try expect(!duplicate.valid, "Duplicate parameter ID accepted")
            let invalid = ParameterDescriptor(id: 0, name: "Broken", unit: "Hz", minimum: 4, maximum: 1, defaultValue: 2)
            try expect(!invalid.valid, "Reversed range accepted")
        }
        try test("cutoff slider has logarithmic range and exact endpoints") {
            let cutoff = try catalog().parameters[0]
            try expect(abs(cutoff.value(at: 0) - cutoff.minimum) < 0.01, "Minimum lost")
            try expect(abs(cutoff.value(at: 1) - cutoff.maximum) < 0.1, "Maximum lost")
            try expect(abs(cutoff.value(at: 0.5) - sqrt(cutoff.minimum * cutoff.maximum)) < 0.1, "Cutoff is not logarithmic")
        }
        try test("portable preset round trip validates metadata and controller safety") {
            let definitions = try catalog().parameters
            let values = definitions.map { ConsolePreset.Value(id: $0.id, value: $0.defaultValue) }
            let preset = ConsolePreset(schemaVersion: 1, channel: 1, cutoffCC: 70, resonanceCC: 71, envelopeCC: 21, parameters: values)
            let encoded = try JSONEncoder().encode(preset)
            let decoded = try JSONDecoder().decode(ConsolePreset.self, from: encoded)
            try expect(decoded.valid(for: definitions), "Valid preset rejected")
            try expect(!String(decoding: encoded, as: UTF8.self).contains("uid"), "Preset includes machine identity")
            let reserved = ConsolePreset(schemaVersion: 1, channel: 1, cutoffCC: 64, resonanceCC: 71, envelopeCC: 21, parameters: values)
            try expect(!reserved.valid(for: definitions), "Sustain route override accepted")
            let future = ConsolePreset(schemaVersion: 2, channel: 1, cutoffCC: 70, resonanceCC: 71, envelopeCC: 21, parameters: values)
            try expect(!future.valid(for: definitions), "Future preset version accepted")
            let invalidValues = [ConsolePreset.Value(id: 0, value: .infinity)] + Array(values.dropFirst())
            let invalid = ConsolePreset(schemaVersion: 1, channel: 1, cutoffCC: 70, resonanceCC: 71, envelopeCC: 21, parameters: invalidValues)
            try expect(!invalid.valid(for: definitions), "Nonfinite parameter accepted")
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
        print("\(cases) device-free console model cases passed")
    }
}
