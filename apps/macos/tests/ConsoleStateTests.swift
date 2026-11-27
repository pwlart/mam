import Foundation

private struct StateTestFailure: Error { let message: String }
private func require(_ condition: @autoclosure () -> Bool, _ message: String) throws {
    if !condition() { throw StateTestFailure(message: message) }
}

private final class TestPreferences: PreferencesStore {
    private var values: [String: Any] = [:]
    func string(forKey key: String) -> String? { values[key] as? String }
    func object(forKey key: String) -> Any? { values[key] }
    func set(_ value: Any?, forKey key: String) { values[key] = value }
    func removeObject(forKey key: String) { values.removeValue(forKey: key) }
}

private func fixtureInventory(midiStatus: String = "ok", sourceID: Int32 = -815) throws -> ConsoleInventory {
    let errors = midiStatus == "error" ? #", "errors":[{"operation":"MIDIClientCreate","os_status":-2}]"# : ""
    let json = """
    {"audio":{"status":"ok","default_output_device_id":214,"devices":[{"id":214,"uid":"test-stable-interface","name":"Test output","alive":true,"output":{"channels":2}}]},"midi":{"status":"\(midiStatus)","sources":[{"unique_id":\(sourceID),"display_name":"Test input","offline":false}]\(errors)}}
    """
    return try JSONDecoder().decode(ConsoleInventory.self, from: Data(json.utf8))
}

private func fixtureParameters() -> ParameterCatalog {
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

// The fake does not create the native adapter or call any hardware service.
// Each completion remains under test control until an explicit delivery.
private final class FakeConsoleBackend: ConsoleBackend, @unchecked Sendable {
    typealias SnapshotReply = @Sendable (Result<EngineSnapshot, ConsoleFailure>) -> Void
    typealias InventoryReply = @Sendable (Result<ConsoleInventory, ConsoleFailure>) -> Void
    private let lock = NSLock()
    private let devices: ConsoleInventory
    private let definitions: ParameterCatalog
    private var requests: [SessionRequest] = []
    private var starts: [@Sendable (Bool) -> Void] = []
    private var snapshots: [SnapshotReply] = []
    private var inventories: [InventoryReply] = []
    private var holdInventories = false
    private var holdParameterReplies = false
    private var parameterReplies: [@Sendable (UInt32?) -> Void] = []
    private var shutdowns: [@Sendable () -> Void] = []
    private var eventLog: [String] = []
    private var visualizationRequests = 0
    private var visualizations: [@Sendable (Result<LiveVisualizationSnapshot, ConsoleFailure>) -> Void] = []
    private var snapshotsRequested = 0
    private var stopsRequested = 0
    private var parameterRequests: [(Int, Float)] = []
    private var preparationRequests: [CapturePreparationRequest] = []
    private var preparationReplies: [@Sendable (Result<PreparedCapture, ConsoleFailure>) -> Void] = []
    private var writtenCaptures: [(String, UInt64)] = []
    private var exportReplies: [@Sendable (Result<CaptureExportResult, ConsoleFailure>) -> Void] = []

    init() throws {
        devices = try fixtureInventory()
        var catalog = fixtureParameters()
        catalog.coreBuild = BuildIdentity(version: "0.1.0", gitRevision: "fixture-core-revision", gitDirty: false)
        definitions = catalog
    }
    private func locked<T>(_ operation: () -> T) -> T {
        lock.lock()
        defer { lock.unlock() }
        return operation()
    }
    var startRequests: [SessionRequest] { locked { requests } }
    var controlRequests: [(Int, Float)] { locked { parameterRequests } }
    var pendingSnapshots: Int { locked { snapshots.count } }
    var visualizationCount: Int { locked { visualizationRequests } }
    var pendingVisualizations: Int { locked { visualizations.count } }
    var snapshotCount: Int { locked { snapshotsRequested } }
    var stopCount: Int { locked { stopsRequested } }
    var shutdownCount: Int { locked { shutdowns.count } }
    var events: [String] { locked { eventLog } }
    var pendingInventories: Int { locked { inventories.count } }
    func holdInventory() { locked { holdInventories = true } }
    func holdControls() { locked { holdParameterReplies = true } }
    var pendingControls: Int { locked { parameterReplies.count } }
    var captureRequests: [CapturePreparationRequest] { locked { preparationRequests } }
    var captureWrites: [(String, UInt64)] { locked { writtenCaptures } }

    func inventory(_ completion: @escaping InventoryReply) {
        let immediate = locked {
            if holdInventories { inventories.append(completion); return false }
            return true
        }
        if immediate { completion(.success(devices)) }
    }
    func parameters(_ completion: @escaping @Sendable (Result<ParameterCatalog, ConsoleFailure>) -> Void) {
        completion(.success(definitions))
    }
    func snapshot(_ completion: @escaping SnapshotReply) {
        locked { snapshotsRequested += 1; snapshots.append(completion) }
    }
    func visualization(_ completion: @escaping @Sendable (Result<LiveVisualizationSnapshot, ConsoleFailure>) -> Void) {
        locked { visualizationRequests += 1; visualizations.append(completion) }
    }
    func deliverVisualization(_ result: Result<LiveVisualizationSnapshot, ConsoleFailure>) throws {
        let reply = locked { visualizations.isEmpty ? nil : visualizations.removeFirst() }
        guard let reply else { throw StateTestFailure(message: "No pending visualization") }
        reply(result)
    }
    func start(_ request: SessionRequest, completion: @escaping @Sendable (Bool) -> Void) {
        locked { requests.append(request); starts.append(completion); eventLog.append("start") }
    }
    func stop() { locked { stopsRequested += 1; eventLog.append("stop") } }
    func panic() { locked { eventLog.append("panic") } }
    func setParameter(_ id: Int, value: Float, completion: @escaping @Sendable (Bool) -> Void) {
        setParameterTracked(id, value: value) { completion($0 != nil) }
    }
    func setParameterTracked(_ id: Int, value: Float, completion: @escaping @Sendable (UInt32?) -> Void) {
        let immediate = locked {
            parameterRequests.append((id, value))
            if holdParameterReplies { parameterReplies.append(completion); return false }
            return true
        }
        if immediate { completion(0) }
    }
    func shutdown(_ completion: @escaping @Sendable () -> Void) {
        locked { shutdowns.append(completion); eventLog.append("shutdown") }
    }
    func prepareCapture(_ request: CapturePreparationRequest, completion: @escaping @Sendable (Result<PreparedCapture, ConsoleFailure>) -> Void) {
        locked { preparationRequests.append(request); preparationReplies.append(completion) }
    }
    func finishPreparation(frames: UInt64 = 480) throws {
        let reply = locked { preparationReplies.isEmpty ? nil : preparationReplies.removeFirst() }
        guard let reply else { throw StateTestFailure(message: "No pending capture preparation") }
        reply(.success(PreparedCapture { [weak self] path, completion in
            guard let self else { return }
            self.locked { self.writtenCaptures.append((path, frames)); self.exportReplies.append(completion) }
        }))
    }
    func failPreparation(_ message: String) throws {
        let reply = locked { preparationReplies.isEmpty ? nil : preparationReplies.removeFirst() }
        guard let reply else { throw StateTestFailure(message: "No pending capture preparation") }
        reply(.failure(ConsoleFailure(message: message)))
    }

    func acknowledgeStart(_ accepted: Bool) throws {
        let reply = locked { starts.isEmpty ? nil : starts.removeFirst() }
        guard let reply else { throw StateTestFailure(message: "No pending Start to acknowledge") }
        reply(accepted)
    }
    func acknowledgeControl(_ accepted: Bool) throws {
        try acknowledgeTrackedControl(accepted ? 0 : nil)
    }
    func acknowledgeTrackedControl(_ token: UInt32?) throws {
        let reply = locked { parameterReplies.isEmpty ? nil : parameterReplies.removeFirst() }
        guard let reply else { throw StateTestFailure(message: "No pending control to acknowledge") }
        reply(token)
    }
    func finishExport(_ result: Result<CaptureExportResult, ConsoleFailure>) throws {
        let reply = locked { exportReplies.isEmpty ? nil : exportReplies.removeFirst() }
        guard let reply else { throw StateTestFailure(message: "No pending capture export") }
        reply(result)
    }
    func deliverSnapshot(_ state: SessionState, restartAllowed: Bool = true, error: String = "", instrument: ConsoleInstrument = .acid,
                         values: [Float] = [], guiValues: [Float?] = [], messages: UInt64 = 0,
                         capture: CaptureStatus = CaptureStatus(), parameterRevisions: [UInt32] = []) throws {
        let reply = locked { snapshots.isEmpty ? nil : snapshots.removeFirst() }
        guard let reply else { throw StateTestFailure(message: "No pending snapshot to deliver") }
        var snapshot = EngineSnapshot()
        snapshot.state = state
        snapshot.restartAllowed = restartAllowed
        snapshot.audioStarted = state == .running
        snapshot.error = error
        snapshot.renderer.instrument = instrument
        snapshot.renderer.parameterValues = values
        snapshot.renderer.guiParameterValues = guiValues
        snapshot.renderer.messages = messages
        snapshot.renderer.parameterRevisions = parameterRevisions
        snapshot.capture = capture
        reply(.success(snapshot))
    }
    func deliverInventory(_ result: Result<ConsoleInventory, ConsoleFailure>) throws {
        let reply = locked { inventories.isEmpty ? nil : inventories.removeFirst() }
        guard let reply else { throw StateTestFailure(message: "No pending inventory to deliver") }
        reply(result)
    }
    func finishShutdown() throws {
        let reply = locked { shutdowns.isEmpty ? nil : shutdowns.removeFirst() }
        guard let reply else { throw StateTestFailure(message: "No pending shutdown to finish") }
        reply()
    }
}

@MainActor
private func until(_ message: String, _ condition: @MainActor () -> Bool) async throws {
    let deadline = ContinuousClock.now.advanced(by: .seconds(5))
    while !condition() {
        guard ContinuousClock.now < deadline else { throw StateTestFailure(message: "Timed out: " + message) }
        await Task.yield()
    }
}

@MainActor
private func readyModel(visualizationNow: @escaping () -> ContinuousClock.Instant = { ContinuousClock.now }) async throws -> (ConsoleModel, FakeConsoleBackend) {
    let backend = try FakeConsoleBackend()
    let model = ConsoleModel(backend: backend, defaults: TestPreferences(), visualizationNow: visualizationNow)
    model.load()
    try await until("metadata and inventory applied") { model.canStart }
    return (model, backend)
}

@MainActor
private func runningModel(visualizationNow: @escaping () -> ContinuousClock.Instant = { ContinuousClock.now }) async throws -> (ConsoleModel, FakeConsoleBackend) {
    let (model, backend) = try await readyModel(visualizationNow: visualizationNow)
    model.start()
    try backend.acknowledgeStart(true)
    try await until("running fixture status requested") { backend.pendingSnapshots == 1 }
    try backend.deliverSnapshot(.running, values: model.parameters.map { $0.defaultValue })
    try await until("running fixture status applied") { model.snapshot.state == .running }
    return (model, backend)
}

@MainActor
private final class CompletionFlag { var finished = false }

@MainActor
private final class CaptureResultProbe {
    var prepared: PreparedCapture?
    var failure: String?
    var completed = false
    func receive(_ result: Result<PreparedCapture, ConsoleFailure>) {
        switch result {
        case .success(let capture): prepared = capture
        case .failure(let error): failure = error.message
        }
        completed = true
    }
}

@main
struct ConsoleStateTests {
    @MainActor
    static func main() async throws {
        var passed = 0
        func test(_ name: String, _ body: @MainActor () async throws -> Void) async throws {
            try await body()
            passed += 1
            print("PASS \(name)")
        }

        try await test("Start stays pending through acknowledgement until a fresh engine snapshot") {
            let (model, backend) = try await readyModel()
            model.start()
            try require(model.pendingStart && !model.canStart, "Start did not immediately disable another start")
            model.start()
            try require(backend.startRequests.count == 1, "Duplicate Start was dispatched before acknowledgement")
            try backend.acknowledgeStart(true)
            try await until("acknowledgement requested snapshot") { backend.pendingSnapshots == 1 }
            try require(model.pendingStart && !model.canStart, "Acknowledgement incorrectly represented successful playback")
            model.start()
            try require(backend.startRequests.count == 1, "Duplicate Start was dispatched before running state")
            try backend.deliverSnapshot(.preparing)
            try await until("preparing state consumed") { model.snapshot.state == .preparing }
            try require(!model.canStart && model.active, "Preparing state enabled another start")
            model.poll()
            try backend.deliverSnapshot(.running)
            try await until("confirmed running state consumed") { model.snapshot.state == .running && !model.pendingStart }
        }

        try await test("a stale idle response cannot re-enable Start after a new request") {
            let (model, backend) = try await readyModel()
            model.poll()
            try require(backend.pendingSnapshots == 1, "Expected idle poll outstanding before Start")
            model.start()
            try backend.acknowledgeStart(true)
            try backend.deliverSnapshot(.idle)
            try await until("fresh poll admitted after stale response discarded") {
                model.poll()
                return backend.pendingSnapshots == 1
            }
            try require(model.pendingStart && !model.canStart, "Stale idle response re-enabled playback start")
            model.start()
            try require(backend.startRequests.count == 1, "Stale response admitted a duplicate Start")
            try backend.deliverSnapshot(.running)
            try await until("running after stale response") { model.snapshot.state == .running }
            try require(!model.canStart, "Running state admitted duplicate Start")
        }

        try await test("loaded preset reaches initial Start request before any live controls") {
            let (model, backend) = try await readyModel()
            let preset = ConsolePreset(schemaVersion: 1, channel: 9, cutoffCC: 70, resonanceCC: 71, envelopeCC: 21,
                parameters: [.init(id: 0, value: 2468), .init(id: 1, value: 0.51), .init(id: 2, value: 0.81), .init(id: 3, value: -27)])
            model.applyPreset(preset)
            model.start()
            guard let request = backend.startRequests.first else { throw StateTestFailure(message: "Preset Start was not dispatched") }
            try require(request.outputID == 214 && request.outputUID == "test-stable-interface" && request.sourceID == -815, "Start lost explicit stable device identities")
            try require(request.channel == 9 && request.cutoffCC == 70 && request.resonanceCC == 71 && request.envelopeCC == 21, "Preset MIDI settings not present at Start")
            try require(request.cutoffHz == 2468 && request.resonance == 0.51 && request.envelopeMod == 0.81 && request.gainDB == -27, "Preset sound values were deferred until after activation")
        }

        try await test("instrument selection is stopped-only and Poly reaches Start with all parameters") {
            let (model, backend) = try await readyModel()
            try require(model.instrument == .acid && model.visibleParameters.count == 8, "Initial acid controls changed")
            model.selectInstrument(.poly)
            try require(model.instrument == .poly && model.visibleParameters.count == 12 && model.canStart, "Poly instrument not selectable")
            model.applyFactorySound(.polyPad)
            model.start()
            guard let request = backend.startRequests.first else { throw StateTestFailure(message: "Poly Start missing") }
            try require(request.instrument == .poly && request.parameters.count == 12, "Instrument or full parameter vector missing")
            try require(request.parameters[5] == 350 && request.parameters[8] == 1600 && request.parameters[3] == -22, "Poly Pad values not present before activation")
            model.selectInstrument(.acid)
            model.applyFactorySound(.acidClassic)
            try require(model.instrument == .poly && model.values[5] == 350, "Active startup allowed sound replacement")
            try backend.acknowledgeStart(true)
            try await until("poly snapshot requested") { backend.pendingSnapshots == 1 }
            try backend.deliverSnapshot(.running, instrument: .poly)
            try await until("poly running state") { model.snapshot.state == .running }
            model.selectInstrument(.acid)
            try require(model.instrument == .poly, "Running session allowed instrument replacement")
        }
        try await test("factory sound keeps the player's channel and controller map") {
            let (model, backend) = try await readyModel()
            model.channel = 7; model.cutoffCC = 20; model.resonanceCC = 21; model.envelopeCC = 22
            model.applyFactorySound(.polyKeys)
            try require(model.channel == 7 && model.cutoffCC == 20 && model.resonanceCC == 21 && model.envelopeCC == 22, "Sound selection reset controller setup")
            try require(model.instrument == .poly && model.values[4] == 2, "Sound did not select Poly waveform")
            try require(backend.startRequests.isEmpty, "Sound selection started playback")
        }
        try await test("invalid preset changes no sound or routing state") {
            let (model, _) = try await readyModel()
            model.applyFactorySound(.polyPluck)
            let before = model.values
            let invalid = ConsolePreset(schemaVersion: 2, instrument: .acid, channel: 4, cutoffCC: 64,
                resonanceCC: 71, envelopeCC: 1, parameters: model.makePreset().parameters)
            model.applyPreset(invalid)
            try require(model.instrument == .poly && model.values == before && model.channel == 1, "Rejected preset partially mutated the console")
        }
        try await test("instrument switch rejects a stale snapshot from the previous selection") {
            let (model, backend) = try await readyModel()
            model.poll()
            model.selectInstrument(.poly)
            try backend.deliverSnapshot(.running)
            try await until("fresh poll after stale selection reply") {
                model.poll()
                return backend.pendingSnapshots == 1
            }
            try require(model.instrument == .poly && model.snapshot.state == .idle && model.canStart, "Stale Acid reply changed the Poly console")
            try backend.deliverSnapshot(.idle)
        }
        try await test("stale same-instrument telemetry cannot replace a new session sound") {
            let (model, backend) = try await readyModel()
            model.start()
            try backend.acknowledgeStart(true)
            try await until("first session status requested") { backend.pendingSnapshots == 1 }
            try backend.deliverSnapshot(.running)
            try await until("first session running") { model.snapshot.state == .running }
            model.stop(); model.poll()
            try backend.deliverSnapshot(.stopped)
            try await until("first session stopped") { model.canStart }
            model.poll() // This reply belongs to the old session generation.
            let oldValues = model.parameters.map { $0.defaultValue }
            let cutoff = model.parameters.first { $0.id == 0 }!
            model.setParameter(cutoff, value: 6400)
            model.start()
            try backend.acknowledgeStart(true)
            try backend.deliverSnapshot(.running, values: oldValues)
            try await until("new generation can poll after stale reply") {
                model.poll()
                return backend.pendingSnapshots == 1
            }
            try require(model.pendingStart && model.values[0] == 6400, "Old same-instrument reply overwrote the new sound or confirmed playback")
            var newValues = oldValues; newValues[0] = 6400
            try backend.deliverSnapshot(.running, values: newValues)
            try await until("new session running accepted") { model.snapshot.state == .running && !model.pendingStart }
            try require(model.values[0] == 6400 && backend.startRequests.count == 2, "Fresh session lost its starting parameters")
        }
        try await test("live controls reject inactive and fractional values and deliver Poly controls") {
            let (model, backend) = try await readyModel()
            let waveform = model.parameters.first { $0.id == 4 }!
            let attack = model.parameters.first { $0.id == 5 }!
            model.setParameter(waveform, value: 2)
            model.setParameter(attack, value: 99)
            try require(model.values[4] == 0 && model.values[5] == 10, "Acid admitted unsupported controls")
            model.selectInstrument(.poly)
            model.start()
            try backend.acknowledgeStart(true)
            try await until("live Poly snapshot requested") { backend.pendingSnapshots == 1 }
            try backend.deliverSnapshot(.running, instrument: .poly)
            try await until("live Poly running") { model.snapshot.state == .running }
            model.setParameter(waveform, value: 0.5)
            try require(model.values[4] == 0, "Fractional waveform admitted")
            model.setParameter(waveform, value: 3)
            model.poll()
            try require(backend.controlRequests.count == 1 && backend.controlRequests[0].0 == 4 && backend.controlRequests[0].1 == 3, "Poly waveform command missing")
            try backend.deliverSnapshot(.running, instrument: .poly)
        }
        try await test("live changes dispatch without waiting for the status polling task") {
            let (model, backend) = try await readyModel()
            model.start()
            try backend.acknowledgeStart(true)
            try await until("running status requested") { backend.pendingSnapshots == 1 }
            try backend.deliverSnapshot(.running)
            try await until("running status consumed") { model.snapshot.state == .running }
            let cutoff = model.parameters.first { $0.id == 0 }!
            model.setParameter(cutoff, value: 3200)
            try require(backend.controlRequests.count == 1 && backend.controlRequests[0].1 == 3200,
                "Live parameter waits for an unrelated status poll instead of reaching the backend")
        }
        try await test("accepted controls resist stale telemetry until renderer consumption is observed") {
            let (model, backend) = try await runningModel()
            backend.holdControls()
            let cutoff = model.parameters.first { $0.id == 0 }!
            let resonance = model.parameters.first { $0.id == 1 }!
            let old = model.parameters.map { $0.defaultValue }
            model.setParameter(cutoff, value: 3200)
            model.poll() // Captures status before the command is acknowledged.
            model.setParameter(resonance, value: 0.4)
            try backend.acknowledgeControl(true)
            try await until("acknowledgement drains next control without a poll") { backend.controlRequests.count == 2 }
            try backend.deliverSnapshot(.running, values: old, guiValues: old.map(Optional.some), messages: 101)
            try await until("old telemetry delivered") { model.snapshot.renderer.messages == 101 }
            try require(model.values[0] == 3200 && model.pendingControlTargets[0] == 3200,
                        "Admission was mistaken for application, or old telemetry reset the slider")
            var actual = old; actual[0] = 6400 // MIDI wins after GUI processing.
            var consumed = old; consumed[0] = 3200
            model.poll()
            try backend.deliverSnapshot(.running, values: actual, guiValues: consumed.map(Optional.some), messages: 102)
            try await until("fresh consumption telemetry delivered") { model.snapshot.renderer.messages == 102 }
            try require(model.pendingControlTargets[0] == nil && model.values[0] == 6400,
                        "GUI consumption echo did not reconcile the actual MIDI-overridden target")
        }
        try await test("tracked receipts distinguish repeated values from older GUI consumption") {
            let (model, backend) = try await runningModel()
            let cutoff = model.parameters.first { $0.id == 0 }!
            let resonance = model.parameters.first { $0.id == 1 }!
            var actual = model.parameters.map { $0.defaultValue }; actual[0] = 80
            var previousGUI = actual; previousGUI[0] = 2400
            var revisions = Array(repeating: UInt32(0), count: 12); revisions[0] = 8
            model.poll()
            try backend.deliverSnapshot(.running, values: actual, guiValues: previousGUI.map(Optional.some),
                messages: 201, parameterRevisions: revisions)
            try await until("older GUI target followed by MIDI observed") { model.snapshot.renderer.messages == 201 }
            backend.holdControls()
            model.setParameter(cutoff, value: 2400) // Same value, different request.
            model.setParameter(resonance, value: 0.4)
            try backend.acknowledgeTrackedControl(9)
            try await until("receipt consumed and next control dispatched") { backend.controlRequests.count == 2 }
            model.poll()
            try backend.deliverSnapshot(.running, values: actual, guiValues: previousGUI.map(Optional.some),
                messages: 202, parameterRevisions: revisions)
            try await until("old receipt delivered") { model.snapshot.renderer.messages == 202 }
            try require(model.pendingControlTargets[0] == 2400 && model.values[0] == 2400,
                        "Old token8 acknowledged a later identical target carrying token9")
            model.poll()
            try backend.deliverSnapshot(.running, values: actual, guiValues: previousGUI.map(Optional.some), messages: 203)
            try await until("missing receipt delivered") { model.snapshot.renderer.messages == 203 }
            try require(model.pendingControlTargets[0] == 2400,
                        "A tracked command fell back to value equality when receipt telemetry was missing")
            revisions[0] = 9
            model.poll()
            try backend.deliverSnapshot(.running, values: actual, guiValues: previousGUI.map(Optional.some),
                messages: 204, parameterRevisions: revisions)
            try await until("matching consumed receipt delivered") { model.snapshot.renderer.messages == 204 }
            try require(model.pendingControlTargets[0] == nil && model.values[0] == 80,
                        "Consumed token9 failed to expose the final MIDI-overridden value")
        }
        try await test("rapid slider gestures coalesce and do not starve other parameters") {
            let (model, backend) = try await runningModel()
            backend.holdControls()
            let cutoff = model.parameters.first { $0.id == 0 }!
            let resonance = model.parameters.first { $0.id == 1 }!
            model.setParameter(cutoff, value: 1000)
            for i in 1...1000 { model.setParameter(cutoff, value: Float(1000 + i)) }
            model.setParameter(resonance, value: 0.4)
            try require(backend.controlRequests.count == 1 && backend.pendingControls == 1,
                        "Gestures created an unbounded native command backlog")
            try backend.acknowledgeControl(true)
            try await until("latest cutoff dispatched") { backend.controlRequests.count == 2 }
            try require(backend.controlRequests[1].0 == 0 && backend.controlRequests[1].1 == 2000,
                        "Coalescing lost the final gesture value")
            model.setParameter(cutoff, value: 3000)
            try backend.acknowledgeControl(true)
            try await until("different parameter dispatched") { backend.controlRequests.count == 3 }
            try require(backend.controlRequests[2].0 == 1 && backend.controlRequests[2].1 == 0.4,
                        "A busy cutoff slider starved the resonance control")
            try backend.acknowledgeControl(true)
            try await until("last cutoff dispatched") { backend.controlRequests.count == 4 }
            try require(backend.controlRequests[3].1 == 3000, "Final queued control was lost")
        }
        try await test("a refused control is reported and returns to actual renderer state") {
            let (model, backend) = try await runningModel()
            backend.holdControls()
            let cutoff = model.parameters.first { $0.id == 0 }!
            model.setParameter(cutoff, value: 3200)
            try backend.acknowledgeControl(false)
            try await until("control refusal reported") { model.message.contains("refused") }
            try require(model.pendingControlTargets[0] == nil, "Rejected target remained waiting for impossible application")
            model.poll()
            try backend.deliverSnapshot(.running, values: model.parameters.map { $0.defaultValue }, messages: 103)
            try await until("actual values restored") { model.snapshot.renderer.messages == 103 }
            try require(model.values[0] == 800, "Rejected command was displayed as applied")
        }
        try await test("Stop discards queued controls and late acceptance cannot flush them") {
            let (model, backend) = try await runningModel()
            backend.holdControls()
            let cutoff = model.parameters.first { $0.id == 0 }!
            model.setParameter(cutoff, value: 1000)
            model.setParameter(cutoff, value: 2000)
            model.stop()
            try require(!model.canEditSound && model.pendingControlTargets.isEmpty, "Stop retained editable pending controls")
            try backend.acknowledgeControl(true)
            model.poll()
            try backend.deliverSnapshot(.stopped, messages: 104)
            try await until("Stop observed") { model.snapshot.state == .stopped }
            try require(backend.controlRequests.count == 1 && model.canEditSound,
                        "An old acceptance sent queued controls after Stop or blocked stopped editing")
        }
        try await test("all continuous slider endpoints are accepted by their native metadata") {
            let (model, backend) = try await readyModel()
            model.selectInstrument(.poly)
            for parameter in model.visibleParameters where parameter.choices.isEmpty {
                model.setParameter(parameter, normalized: 0)
                try require(model.values[parameter.id] == parameter.minimum, "Slider minimum rejected for " + parameter.name)
                model.setParameter(parameter, normalized: 1)
                try require(model.values[parameter.id] == parameter.maximum, "Slider maximum rejected for " + parameter.name)
            }
            try require(backend.controlRequests.isEmpty && backend.startRequests.isEmpty,
                        "Stopped sound editing sent live commands or started playback")
        }
        try await test("the model displays the core identity supplied by native metadata") {
            let (model, _) = try await readyModel()
            try require(model.coreBuild?.gitRevision == "fixture-core-revision" && model.coreBuild?.gitDirty == false,
                        "Core identity was missing or replaced by the console identity")
        }
        try await test("capture freezes before the save panel and preserves requested sound plus unapplied controls") {
            let (model, backend) = try await runningModel()
            let empty = CaptureResultProbe()
            model.prepareCapture { empty.receive($0) }
            try require(backend.captureRequests.isEmpty && empty.failure != nil, "Empty history was exported")
            model.poll()
            try backend.deliverSnapshot(.running, messages: 105,
                capture: CaptureStatus(frames: 480, totalFrames: 480, sampleRate: 48000))
            try await until("capture availability observed") { model.canExportCapture }
            backend.holdControls()
            model.setParameter(model.parameters.first { $0.id == 0 }!, value: 3200)
            let ready = CaptureResultProbe()
            model.prepareCapture { ready.receive($0) }
            let duplicate = CaptureResultProbe()
            model.prepareCapture { duplicate.receive($0) }
            try require(model.captureBusy && !model.canExportCapture && backend.captureRequests.count == 1,
                        "Export admitted duplicate work or did not show progress")
            try require(duplicate.failure != nil && backend.captureWrites.isEmpty,
                        "Duplicate preparation was accepted or output was written before choosing a path")
            let request = backend.captureRequests[0]
            try require(request.pendingTargets[0] == 3200 && request.requestedPreset.parameters.first { $0.id == 0 }?.value == 3200,
                        "Capture context lost the requested-but-unapplied target")
            try backend.finishPreparation(frames: 480)
            try await until("prepared result received") { ready.completed }
            guard let frozen = ready.prepared else { throw StateTestFailure(message: "Prepared audio missing") }
            try require(model.captureBusy && backend.captureWrites.isEmpty,
                        "Prepared capture lost its busy state or wrote before the save panel")

            // The player and its controls keep changing while the filename chooser is open.
            model.setParameter(model.parameters.first { $0.id == 0 }!, value: 1600)
            model.poll()
            try backend.deliverSnapshot(.running, messages: 106,
                capture: CaptureStatus(frames: 480000, totalFrames: 960000, sampleRate: 48000))
            try await until("later playing history observed") { model.snapshot.renderer.messages == 106 }
            model.savePreparedCapture(frozen, to: URL(fileURLWithPath: "/generated-capture.wav"))
            model.savePreparedCapture(frozen, to: URL(fileURLWithPath: "/duplicate-capture.wav"))
            model.cancelPreparedCapture() // An already-started file write cannot be cancelled this way.
            try require(backend.captureRequests.count == 1 && backend.captureWrites.count == 1 &&
                        backend.captureWrites[0].1 == 480 && model.captureBusy,
                        "Save recaptured newer audio, wrote twice, or cancellation raced the writer")
            try require(backend.captureRequests[0].pendingTargets[0] == 3200,
                        "The chooser changed the frozen capture context")
            try require(backend.startRequests.count == 1 && backend.stopCount == 0,
                        "Export started or stopped playback")
            try backend.finishExport(.success(CaptureExportResult(wavPath: "/generated-capture.wav",
                metadataPath: "/generated-capture.wav.json", frames: 480, sampleRate: 48000)))
            try await until("export completion observed") { !model.captureBusy }
            try require(model.captureMessage.contains("480 frames") && model.canExportCapture,
                        "Export completion did not report the saved result or allow a new export")
        }
        try await test("stopped capture exports without playback and reports failures for retry") {
            let (model, backend) = try await readyModel()
            model.poll()
            try backend.deliverSnapshot(.stopped,
                capture: CaptureStatus(frames: 441, totalFrames: 882, sampleRate: 44100))
            try await until("stopped history available") { model.canExportCapture }
            let ready = CaptureResultProbe()
            model.prepareCapture { ready.receive($0) }
            try backend.finishPreparation(frames: 441)
            try await until("stopped capture prepared") { ready.completed }
            guard let capture = ready.prepared else { throw StateTestFailure(message: "Stopped capture missing") }
            model.savePreparedCapture(capture, to: URL(fileURLWithPath: "/existing-capture.wav"))
            try backend.finishExport(.failure(ConsoleFailure(message: "Destination already exists")))
            try await until("export failure delivered") { !model.captureBusy }
            try require(model.captureMessage.contains("Destination already exists") && model.canExportCapture,
                        "Export failure was hidden or prevented retry")
            try require(backend.startRequests.isEmpty && backend.stopCount == 0,
                        "Stopped export activated a device")
        }
        try await test("capture preparation errors release busy state and permit retry") {
            let (model, backend) = try await readyModel()
            model.poll()
            try backend.deliverSnapshot(.stopped, capture: CaptureStatus(frames: 441, sampleRate: 44100))
            try await until("history available before failed copy") { model.canExportCapture }
            let first = CaptureResultProbe()
            model.prepareCapture { first.receive($0) }
            try backend.failPreparation("Audio history is temporarily unavailable")
            try await until("copy failure delivered") { first.completed }
            try require(first.failure != nil && model.captureMessage.contains("temporarily unavailable") && model.canExportCapture,
                        "Preparation failure was hidden or blocked retry")
            let retry = CaptureResultProbe()
            model.prepareCapture { retry.receive($0) }
            try require(backend.captureRequests.count == 2 && model.captureBusy && backend.captureWrites.isEmpty,
                        "Retry did not request another copy or wrote a file")
            try backend.finishPreparation()
            try await until("retry prepared") { retry.completed }
            model.cancelPreparedCapture()
        }
        try await test("cancelling the save panel discards its handle and rejects a stale save") {
            let (model, backend) = try await readyModel()
            model.poll()
            try backend.deliverSnapshot(.stopped, capture: CaptureStatus(frames: 441, sampleRate: 44100))
            try await until("history available before cancelled save") { model.canExportCapture }
            let ready = CaptureResultProbe()
            model.prepareCapture { ready.receive($0) }
            try backend.finishPreparation()
            try await until("cancelled capture prepared") { ready.completed }
            guard let capture = ready.prepared else { throw StateTestFailure(message: "Prepared capture missing") }
            model.cancelPreparedCapture()
            model.savePreparedCapture(capture, to: URL(fileURLWithPath: "/cancelled.wav"))
            try require(model.canExportCapture && backend.captureWrites.isEmpty && model.captureMessage.contains("cancelled"),
                        "Cancelling kept the export busy or allowed a stale handle to write")
        }
        try await test("late capture preparation cannot replace a new capture after cancellation") {
            let (model, backend) = try await readyModel()
            model.poll()
            try backend.deliverSnapshot(.stopped, capture: CaptureStatus(frames: 441, sampleRate: 44100))
            try await until("history available before cancelled copy") { model.canExportCapture }
            let cancelled = CaptureResultProbe()
            model.prepareCapture { cancelled.receive($0) }
            model.cancelPreparedCapture()
            let current = CaptureResultProbe()
            model.prepareCapture { current.receive($0) }
            try backend.finishPreparation(frames: 111)
            try await until("stale preparation rejected") { cancelled.completed }
            try require(cancelled.failure != nil && cancelled.prepared == nil && model.captureBusy && !current.completed,
                        "Old preparation became the new capture or cleared its busy state")
            try backend.finishPreparation(frames: 222)
            try await until("current preparation accepted") { current.completed }
            guard let capture = current.prepared else { throw StateTestFailure(message: "Current capture missing") }
            model.savePreparedCapture(capture, to: URL(fileURLWithPath: "/current.wav"))
            try require(backend.captureWrites.count == 1 && backend.captureWrites[0].1 == 222,
                        "Save used the cancelled capture")
            try backend.finishExport(.success(CaptureExportResult(wavPath: "/current.wav", metadataPath: "/current.json", frames: 222, sampleRate: 44100)))
            try await until("current write finished") { !model.captureBusy }
        }
        try await test("shutdown ignores a pending capture result and never writes it") {
            let (model, backend) = try await readyModel()
            model.poll()
            try backend.deliverSnapshot(.stopped, capture: CaptureStatus(frames: 441, sampleRate: 44100))
            try await until("history available before shutdown") { model.canExportCapture }
            let preparing = CaptureResultProbe()
            model.prepareCapture { preparing.receive($0) }
            let closed = CompletionFlag()
            model.shutdown { closed.finished = true }
            try backend.finishPreparation()
            try await until("shutdown rejects prepared result") { preparing.completed }
            try require(preparing.failure != nil && preparing.prepared == nil && !model.canExportCapture && backend.captureWrites.isEmpty,
                        "Shutdown delivered an exportable capture or activated its writer")
            try backend.finishShutdown()
            try await until("asynchronous shutdown finished") { closed.finished }
        }
        try await test("Stop during pending Start is delivered once without allowing a second Start") {
            let (model, backend) = try await readyModel()
            model.start()
            model.stop()
            try require(backend.events == ["start", "stop"] && backend.stopCount == 1, "Stop during startup was dropped or reordered")
            try require(model.pendingStart && !model.canStart, "Stop enabled restart before cleanup acknowledgement")
            model.start()
            try require(backend.startRequests.count == 1, "A second Start raced startup cancellation")
            try backend.acknowledgeStart(true)
            try await until("startup cancellation snapshot requested") { backend.pendingSnapshots == 1 }
            try backend.deliverSnapshot(.stopped)
            try await until("restart available after confirmed stop") { model.canStart }
        }

        try await test("failed cleanup blocks restart and cannot be cleared by another Start") {
            let (model, backend) = try await readyModel()
            model.start()
            try backend.acknowledgeStart(true)
            try await until("failure snapshot requested") { backend.pendingSnapshots == 1 }
            try backend.deliverSnapshot(.failed, restartAllowed: false)
            try await until("failure snapshot consumed") { model.snapshot.state == .failed }
            try require(!model.canStart && !model.snapshot.restartAllowed, "Cleanup quarantine was ignored")
            model.start()
            try require(backend.startRequests.count == 1, "Restart was sent despite cleanup quarantine")
        }

        try await test("shutdown waits for backend completion and ignores late UI work") {
            let (model, backend) = try await readyModel()
            model.poll()
            let snapshotsBefore = backend.snapshotCount
            let completion = CompletionFlag()
            model.shutdown { completion.finished = true }
            try require(model.terminating && backend.shutdownCount == 1 && !completion.finished, "Shutdown was treated as synchronous completion")
            model.poll()
            model.start()
            try require(backend.snapshotCount == snapshotsBefore && backend.startRequests.isEmpty, "Shutdown admitted more native work")
            try backend.deliverSnapshot(.running)
            try backend.finishShutdown()
            try await until("native shutdown completion delivered") { completion.finished }
            try require(model.snapshot.state == .idle && model.terminating, "Late response changed the closing UI state")
        }

        try await test("failed refresh invalidates cached devices until a successful retry without autoplay") {
            let (model, backend) = try await readyModel()
            let selected = model.selection
            backend.holdInventory()
            model.refresh()
            try require(model.refreshing && model.inventory == nil && !model.canStart, "Refresh retained playable stale inventory")
            model.start()
            try require(backend.startRequests.isEmpty, "Start raced an outstanding inventory")
            try backend.deliverInventory(.failure(ConsoleFailure(message: "Inventory transport failed")))
            try await until("failed refresh consumed") { !model.refreshing }
            try require(model.inventory == nil && !model.canStart && model.selection == selected, "Failed refresh retained stale endpoints or lost saved identities")
            try require(model.displayedError.contains("Inventory transport failed"), "Refresh failure was hidden")
            model.refresh()
            try backend.deliverInventory(.success(try fixtureInventory()))
            try await until("recovered inventory consumed") { !model.refreshing && model.canStart }
            try require(model.selection == selected && model.displayedError.isEmpty, "Recovery retained a stale discovery error or replaced saved identity")
            try require(backend.startRequests.isEmpty, "Recovery activated playback automatically")
        }

        try await test("fatal MIDI discovery cannot use supplied stale rows and reports native failure") {
            let (model, backend) = try await readyModel()
            backend.holdInventory()
            model.refresh()
            try backend.deliverInventory(.success(try fixtureInventory(midiStatus: "error")))
            try await until("service failure consumed") { !model.refreshing }
            try require(!model.canStart && model.inventory?.inputs.isEmpty == true, "Fatal service result admitted stale MIDI rows")
            try require(model.displayedError.contains("MIDI service unavailable") && model.displayedError.contains("MIDIClientCreate failed: -2"), "Native discovery reason was lost")
            try require(model.connectionGuidance.contains("does not establish"), "Service error was described as a disconnected keyboard")
        }

        try await test("missing saved input stays selected and needs explicit replacement") {
            let (model, backend) = try await readyModel()
            backend.holdInventory()
            model.refresh()
            try backend.deliverInventory(.success(try fixtureInventory(sourceID: -923)))
            try await until("changed endpoint inventory consumed") { !model.refreshing }
            try require(model.selection.midiID == -815 && !model.canStart, "Missing saved source fell back to a different input")
            try require(model.connectionGuidance.contains("saved MIDI input"), "Missing source was not distinguished from service failure")
            model.selectMIDI(-923)
            try require(model.canStart && backend.startRequests.isEmpty, "Explicit replacement was not admitted or activated audio")
        }

        try await test("new Start clears the previous session error while awaiting fresh status") {
            let (model, backend) = try await readyModel()
            model.poll()
            try backend.deliverSnapshot(.failed, error: "Previous MIDI startup failed")
            try await until("previous failure consumed") { model.snapshot.state == .failed }
            try require(model.displayedError.contains("Previous MIDI startup failed"), "Last session error was hidden")
            model.start()
            try require(model.pendingStart && model.displayedError.isEmpty, "A previous error appeared as the new Start outcome")
        }

        try await test("signal analysis is running-only and limited to one request at fifteen hertz") {
            var now = ContinuousClock.now
            let (model, backend) = try await readyModel(visualizationNow: { now })
            try require(!model.visualizationHeld, "A newly opened console did not default to Live")
            model.pollVisualization()
            try require(backend.visualizationCount == 0, "Idle polling analyzed or activated a device")
            model.start()
            try backend.acknowledgeStart(true)
            try await until("visual fixture session status requested") { backend.pendingSnapshots == 1 }
            try backend.deliverSnapshot(.running, values: model.parameters.map { $0.defaultValue })
            try await until("visual fixture running") { model.snapshot.state == .running }
            try require(!model.visualizationHeld, "Starting playback unexpectedly held the display")
            model.pollVisualization()
            now = now.advanced(by: .seconds(1))
            for _ in 0..<100 { model.pollVisualization() }
            try require(backend.visualizationCount == 1, "A slow analysis queued extra work")
            try backend.deliverVisualization(.success(fixtureVisualization()))
            try await until("signal applied") { model.visualization.available }
            model.pollVisualization()
            try require(backend.visualizationCount == 2, "Fresh analysis did not resume")
            try backend.deliverVisualization(.success(fixtureVisualization(endFrame: 9000)))
            try await until("second signal applied") { model.visualization.endFrame == 9000 }
            now = now.advanced(by: .milliseconds(66))
            model.pollVisualization()
            try require(backend.visualizationCount == 2, "Analysis exceeded the fifteen-hertz cap")
            now = now.advanced(by: .milliseconds(1))
            model.pollVisualization()
            try require(backend.visualizationCount == 3, "Analysis did not resume at its next interval")
            try require(backend.startRequests.count == 1 && backend.stopCount == 0 && backend.controlRequests.isEmpty, "Visualization changed playback")
        }

        try await test("selecting Live repeatedly preserves the outstanding frame and request bound") {
            var now = ContinuousClock.now
            let (model, backend) = try await runningModel(visualizationNow: { now })
            model.pollVisualization()
            for _ in 0..<20 { model.setVisualizationHeld(false) }
            try require(!model.visualizationHeld && backend.visualizationCount == 1 && backend.pendingVisualizations == 1,
                        "Selecting the current Live mode queued more analysis or selected Hold")
            try backend.deliverVisualization(.success(fixtureVisualization()))
            try await until("Live-selected in-flight result retained") { model.visualization.endFrame == 8192 }
            for _ in 0..<20 { model.setVisualizationHeld(false) }
            try require(backend.visualizationCount == 1, "Repeated Live selection bypassed the polling cadence")
            now = now.advanced(by: .milliseconds(67))
            model.pollVisualization()
            try require(backend.visualizationCount == 2, "Live selection stopped subsequent analysis")
            try backend.deliverVisualization(.success(fixtureVisualization(endFrame: 12288)))
            try await until("Live-selected stream advances") { model.visualization.endFrame == 12288 }
            try require(backend.startRequests.count == 1 && backend.stopCount == 0 && backend.controlRequests.isEmpty,
                        "Changing display mode changed audio playback")
        }

        try await test("explicit Live resumes held analysis immediately without waiting for another view tick") {
            var now = ContinuousClock.now
            let (model, backend) = try await runningModel(visualizationNow: { now })
            model.pollVisualization()
            try backend.deliverVisualization(.success(fixtureVisualization()))
            try await until("display before explicit Hold") { model.visualization.endFrame == 8192 }
            model.setVisualizationHeld(true)
            for _ in 0..<20 { model.setVisualizationHeld(true) }
            now = now.advanced(by: .seconds(1))
            model.pollVisualization()
            try require(model.visualizationHeld && backend.visualizationCount == 1 && model.visualization.endFrame == 8192,
                        "Explicit Hold did not freeze the display")
            model.setVisualizationHeld(false)
            try require(!model.visualizationHeld && backend.visualizationCount == 2 && backend.pendingVisualizations == 1,
                        "Selecting Live waited for another polling tick or did not request analysis")
            try backend.deliverVisualization(.success(fixtureVisualization(endFrame: 48000)))
            try await until("explicit Live frame arrives") { model.visualization.endFrame == 48000 }
            try require(model.snapshot.state == .running && backend.stopCount == 0 && backend.controlRequests.isEmpty,
                        "Holding and resuming the display changed playback")
        }

        try await test("Hold freezes only the display and rejects its outstanding analysis") {
            var now = ContinuousClock.now
            let (model, backend) = try await runningModel(visualizationNow: { now })
            model.pollVisualization()
            try backend.deliverVisualization(.success(fixtureVisualization()))
            try await until("initial signal") { model.visualization.available }
            now = now.advanced(by: .seconds(1)); model.pollVisualization()
            model.toggleVisualizationHold()
            try backend.deliverVisualization(.success(fixtureVisualization(endFrame: 16000)))
            for _ in 0..<10 { model.pollVisualization() }
            try require(model.visualizationHeld && backend.visualizationCount == 2, "Hold admitted analysis")
            model.toggleVisualizationHold()
            try await until("fresh analysis after Hold") { model.pollVisualization(); return backend.visualizationCount == 3 }
            try require(model.visualization.endFrame == 8192, "An old in-flight result escaped Hold")
            try backend.deliverVisualization(.success(fixtureVisualization(endFrame: 24000)))
            try await until("unheld result") { model.visualization.endFrame == 24000 }
            try require(model.snapshot.state == .running && backend.stopCount == 0 && backend.controlRequests.isEmpty, "Hold changed the synth")
        }

        try await test("Stop retains the last visual and new Start discards older session results") {
            var now = ContinuousClock.now
            let (model, backend) = try await runningModel(visualizationNow: { now })
            model.pollVisualization()
            try backend.deliverVisualization(.success(fixtureVisualization()))
            try await until("initial running visual") { model.visualization.available }
            now = now.advanced(by: .seconds(1)); model.pollVisualization()
            model.setVisualizationHeld(true)
            try require(model.visualizationHeld, "Fixture did not select Hold before restarting")
            model.stop()
            model.poll()
            try backend.deliverSnapshot(.stopped)
            try await until("stopped visual fixture") { model.canStart }
            try require(model.visualization.endFrame == 8192, "Stop erased the displayed waveform")
            model.pollVisualization()
            try require(backend.visualizationCount == 2, "Stopped view analyzed retained history repeatedly")
            model.start()
            try require(!model.visualization.available && !model.visualizationHeld, "New Start kept stale signal")
            try backend.acknowledgeStart(true)
            try await until("next session status requested") { backend.pendingSnapshots == 1 }
            try backend.deliverSnapshot(.running)
            try await until("next session running") { model.snapshot.state == .running }
            try backend.deliverVisualization(.success(fixtureVisualization(endFrame: 50000)))
            try await until("old request drained before current request") { model.pollVisualization(); return backend.visualizationCount == 3 }
            try require(!model.visualization.available, "Old-session trace entered the new session")
            try backend.deliverVisualization(.success(fixtureVisualization(endFrame: 10000)))
            try await until("new session signal") { model.visualization.endFrame == 10000 }
        }

        try await test("analysis errors and malformed values preserve playback and the last display") {
            var now = ContinuousClock.now
            let (model, backend) = try await runningModel(visualizationNow: { now })
            model.pollVisualization()
            try backend.deliverVisualization(.success(fixtureVisualization()))
            try await until("signal before failure") { model.visualization.available }
            now = now.advanced(by: .seconds(1)); model.pollVisualization()
            try backend.deliverVisualization(.failure(ConsoleFailure(message: "Snapshot changed; retry")))
            try await until("analysis error visible") { !model.visualizationMessage.isEmpty }
            try require(model.snapshot.state == .running && model.displayedError.isEmpty && model.visualization.endFrame == 8192, "Visualization failure became playback failure")
            now = now.advanced(by: .seconds(1)); model.pollVisualization()
            var invalid = fixtureVisualization(endFrame: 9000); invalid.bands[0].dbfs = .nan
            try backend.deliverVisualization(.success(invalid))
            try await until("invalid analysis reported") { model.visualizationMessage.contains("invalid data") }
            try require(model.visualization.endFrame == 8192, "Nonfinite telemetry reached the view")
            now = now.advanced(by: .seconds(1)); model.pollVisualization()
            try backend.deliverVisualization(.success(fixtureVisualization(endFrame: 10000)))
            try await until("analysis recovered") { model.visualization.endFrame == 10000 }
            try require(model.visualizationMessage.isEmpty && backend.stopCount == 0, "Analysis could not recover independently")
        }

        try await test("shutdown ignores an outstanding signal result without an extra analysis request") {
            let (model, backend) = try await runningModel()
            model.pollVisualization()
            let flag = CompletionFlag()
            model.shutdown { flag.finished = true }
            try backend.deliverVisualization(.success(fixtureVisualization()))
            try backend.finishShutdown()
            try await until("visual shutdown complete") { flag.finished }
            model.pollVisualization()
            try require(!model.visualization.available && backend.visualizationCount == 1, "Shutdown admitted stale signal data")
        }

        print("\(passed) device-free console lifecycle cases passed")
    }
}
