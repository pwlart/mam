import Foundation

struct StateTestFailure: Error { let message: String }
func require(_ condition: @autoclosure () -> Bool, _ message: String) throws {
    if !condition() { throw StateTestFailure(message: message) }
}

final class TestPreferences: PreferencesStore {
    private var values: [String: Any] = [:]
    func string(forKey key: String) -> String? { values[key] as? String }
    func object(forKey key: String) -> Any? { values[key] }
    func set(_ value: Any?, forKey key: String) { values[key] = value }
    func removeObject(forKey key: String) { values.removeValue(forKey: key) }
}

func fixtureInventory(midiStatus: String = "ok", sourceID: Int32 = -815) throws -> ConsoleInventory {
    let errors = midiStatus == "error" ? #", "errors":[{"operation":"MIDIClientCreate","os_status":-2}]"# : ""
    let json = """
    {"audio":{"status":"ok","default_output_device_id":214,"devices":[{"id":214,"uid":"test-stable-interface","name":"Test output","alive":true,"output":{"channels":2}}]},"midi":{"status":"\(midiStatus)","sources":[{"unique_id":\(sourceID),"display_name":"Test input","offline":false}]\(errors)}}
    """
    return try JSONDecoder().decode(ConsoleInventory.self, from: Data(json.utf8))
}

func fixtureParameters() -> ParameterCatalog {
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
final class FakeConsoleBackend: ConsoleBackend, @unchecked Sendable {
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
        catalog.coreBuild = BuildIdentity(version: "0.1.0", gitRevision: "fixture-core-revision", gitDirty: false, buildType: "Release")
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
        try deliverSnapshot(snapshot)
    }
    func deliverSnapshot(_ snapshot: EngineSnapshot) throws {
        let reply = locked { snapshots.isEmpty ? nil : snapshots.removeFirst() }
        guard let reply else { throw StateTestFailure(message: "No pending snapshot to deliver") }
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
func until(_ message: String, _ condition: @MainActor () -> Bool) async throws {
    let deadline = ContinuousClock.now.advanced(by: .seconds(5))
    while !condition() {
        guard ContinuousClock.now < deadline else { throw StateTestFailure(message: "Timed out: " + message) }
        await Task.yield()
    }
}

@MainActor
func readyModel(visualizationNow: @escaping () -> ContinuousClock.Instant = { ContinuousClock.now }) async throws -> (ConsoleModel, FakeConsoleBackend) {
    let backend = try FakeConsoleBackend()
    let model = ConsoleModel(backend: backend, defaults: TestPreferences(), visualizationNow: visualizationNow)
    model.load()
    try await until("metadata and inventory applied") { model.canStart }
    return (model, backend)
}

@MainActor
func runningModel(visualizationNow: @escaping () -> ContinuousClock.Instant = { ContinuousClock.now }) async throws -> (ConsoleModel, FakeConsoleBackend) {
    let (model, backend) = try await readyModel(visualizationNow: visualizationNow)
    model.start()
    try backend.acknowledgeStart(true)
    try await until("running fixture status requested") { backend.pendingSnapshots == 1 }
    try backend.deliverSnapshot(.running, values: model.parameters.map { $0.defaultValue })
    try await until("running fixture status applied") { model.snapshot.state == .running }
    return (model, backend)
}
