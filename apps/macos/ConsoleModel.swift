import Foundation
import SwiftUI

enum ConsoleFileOperation { case idle, loading, saving }

@MainActor
final class ConsoleModel: ObservableObject {
    @Published private(set) var inventory: ConsoleInventory?
    @Published private(set) var selection: DeviceSelection
    @Published private(set) var snapshot = EngineSnapshot()
    @Published private(set) var parameters: [ParameterDescriptor] = []
    @Published private(set) var instruments: [InstrumentDescriptor] = []
    @Published private(set) var coreBuild: BuildIdentity?
    @Published private(set) var instrument: ConsoleInstrument = .acid
    @Published private(set) var values: [Int: Float] = [:]
    @Published private(set) var soundName = "Acid default"
    private var loadedSoundValues: [Int: Float] = [:]
    var soundLabel: String { soundName + (values == loadedSoundValues ? "" : " · Modified") }

    // Accepted UI intent is distinct from renderer state. A target stays here
    // until a fresh snapshot proves that the audio consumer has seen it.
    @Published private(set) var pendingControlTargets: [Int: Float] = [:]
    @Published private(set) var refreshing = false
    @Published private(set) var pendingStart = false
    @Published private(set) var terminating = false
    @Published private(set) var message = ""
    @Published private(set) var inventoryMessage = ""
    @Published private(set) var captureBusy = false
    @Published private(set) var captureMessage = ""
    @Published private(set) var visualization = LiveVisualizationSnapshot.empty
    @Published private(set) var visualizationMessage = ""
    @Published private(set) var visualizationHeld = false
    @Published var fileOperation = ConsoleFileOperation.idle
    @Published var controllerMap = ConsoleControllerMap()
    private let backend: any ConsoleBackend
    private let preferences: ConsolePreferences
    private let visualizationNow: () -> ContinuousClock.Instant
    private var visualizationInFlight = false
    private var lastVisualizationRequest: ContinuousClock.Instant?
    private var visualizationEpoch: UInt64 = 0
    private var pollInFlight = false
    private var startedLoading = false
    private var editingParameters = Set<Int>()
    private var pendingParameters: [Int: Float] = [:]
    private var pendingParameterOrder: [Int] = []
    private var parameterCommandInFlight = false
    private var inFlightParameterID: Int?
    private var parameterRevisions: [Int: UInt64] = [:]
    private var acceptedParameterRevisions: [Int: UInt64] = [:]
    private var expectedParameterTokens: [Int: UInt32] = [:]
    private var nextParameterRevision: UInt64 = 0
    private var stopRequested = false
    private var preparedCapture: PreparedCapture?
    private var captureSaving = false
    private var captureEpoch: UInt64 = 0
    private var stateEpoch: UInt64 = 0
    private var startAcknowledged = false

    init(backend: any ConsoleBackend, defaults: any PreferencesStore = UserDefaults.standard,
         visualizationNow: @escaping () -> ContinuousClock.Instant = { ContinuousClock.now }) {
        self.backend = backend
        self.visualizationNow = visualizationNow
        self.preferences = ConsolePreferences(defaults: defaults)
        self.selection = preferences.loadSelection()
    }

    var liveController: ControllerReadings? {
        guard snapshot.state == .running, !pendingStart, !terminating else { return nil }
        return snapshot.renderer.controller
    }

    var active: Bool { snapshot.state.active || pendingStart || terminating }
    var canStart: Bool {
        !active && !refreshing && fileOperation != .loading && snapshot.restartAllowed &&
        makePreset().valid(for: parameters) &&
        inventory.map { selection.canStart(in: $0) } == true
    }
    var selectedInstrument: InstrumentDescriptor? { instruments.first { $0.id == instrument } }
    var canExportCapture: Bool { snapshot.capture.available && !captureBusy && !terminating }
    var visibleParameters: [ParameterDescriptor] { parameters.filter { $0.supports(instrument) } }
    var canEditSound: Bool { !pendingStart && !terminating && !stopRequested && snapshot.state != .preparing && snapshot.state != .stopping }
    var displayedError: String {
        let messages = [snapshot.error, message, inventoryMessage].filter { !$0.isEmpty }
        return messages.joined(separator: "\n")
    }
    var connectionGuidance: String {
        if refreshing { return "Refreshing audio and MIDI devices…" }
        guard let inventory else {
            return inventoryMessage.isEmpty ? "Refresh to discover audio and MIDI devices." : "Device discovery failed. Refresh to retry."
        }
        if !inventory.audio.available || !inventory.midi.available {
            return "Device service access failed. This does not establish that the keyboard is disconnected. Refresh to retry; if it persists, quit and reopen MAM."
        }
        if let uid = selection.audioUID, inventory.output(for: uid) == nil {
            return "The saved audio output is not currently available. Reconnect it and refresh, or select another output explicitly."
        }
        if let id = selection.midiID, inventory.input(for: id) == nil {
            return "The saved MIDI input is not currently available. Reconnect it and refresh, or select another input explicitly."
        }
        if inventory.outputs.isEmpty || inventory.inputs.isEmpty {
            return "Connect an audio output and a MIDI input, then refresh."
        }
        return ""
    }

    func load() {
        guard !startedLoading else { return }
        startedLoading = true
        backend.parameters { [weak self] result in
            Task { @MainActor in
                guard let self, !self.terminating else { return }
                switch result {
                case .success(let catalog) where catalog.valid:
                    self.coreBuild = catalog.coreBuild
                    self.instruments = catalog.instruments.sorted { $0.id.rawValue < $1.id.rawValue }
                    self.parameters = catalog.parameters.sorted { $0.id < $1.id }
                    self.values = Dictionary(uniqueKeysWithValues: catalog.parameters.map { ($0.id, $0.defaultValue) })
                    self.loadedSoundValues = self.values
                case .success: self.message = "The engine parameter definitions are invalid. Playback is disabled."
                case .failure(let failure): self.message = failure.message
                }
            }
        }
        refresh()
    }

    func refresh() {
        guard !refreshing, !active else { return }
        refreshing = true
        // Once a new inventory is requested, old endpoint presence cannot
        // authorize Start if this request fails or is still in flight.
        inventory = nil
        inventoryMessage = ""
        backend.inventory { [weak self] result in
            Task { @MainActor in
                guard let self, !self.terminating else { return }
                self.refreshing = false
                switch result {
                case .success(let inventory):
                    self.inventory = inventory
                    self.selection.resolveInitialChoices(in: inventory)
                    self.inventoryMessage = inventory.diagnosticSummary
                case .failure(let failure):
                    self.inventory = nil
                    self.inventoryMessage = failure.message
                }
            }
        }
    }

    func selectAudio(_ uid: String) {
        guard !active else { return }
        selection.audioUID = uid.isEmpty ? nil : uid
        preferences.save(selection)
    }
    func selectMIDI(_ id: Int32) {
        guard !active else { return }
        selection.midiID = id == 0 ? nil : id
        preferences.save(selection)
    }

    func selectInstrument(_ selected: ConsoleInstrument) {
        guard !active, selected != instrument, instruments.contains(where: { $0.id == selected }) else { return }
        instrument = selected
        soundName = selected == .acid ? "Acid default" : "Poly default"
        resetVisualization()
        values = Dictionary(uniqueKeysWithValues: parameters.map { ($0.id, $0.defaultValue) })
        loadedSoundValues = values
        clearControlIntent()
        editingParameters.removeAll()
        stateEpoch &+= 1
        message = ""
    }

    func start() {
        guard canStart, let inventory, let output = inventory.output(for: selection.audioUID),
              let input = inventory.input(for: selection.midiID) else { return }
        pendingStart = true
        resetVisualization()
        stopRequested = false
        startAcknowledged = false
        stateEpoch &+= 1
        message = ""
        snapshot.error = ""
        editingParameters.removeAll()
        clearControlIntent()
        preferences.save(selection)
        let request = SessionRequest(outputID: output.id, outputUID: output.uid, sourceID: input.uniqueID, channel: UInt8(controllerMap.channel),
            cutoffCC: UInt8(controllerMap.cutoffCC), resonanceCC: UInt8(controllerMap.resonanceCC), envelopeCC: UInt8(controllerMap.envelopeCC),
            instrument: instrument, parameters: parameters.map { values[$0.id] ?? $0.defaultValue })
        backend.start(request) { [weak self] accepted in
            Task { @MainActor in
                guard let self, !self.terminating else { return }
                self.startAcknowledged = accepted
                if !accepted {
                    self.pendingStart = false
                    self.message = "The engine could not start this session. Check its status below."
                }
                self.poll()
            }
        }
    }

    func stop() {
        guard active else { return }
        stopRequested = true
        visualizationEpoch &+= 1
        clearControlIntent()
        backend.stop()
    }
    func panic() { guard snapshot.state == .running else { return }; backend.panic() }

    func setEditing(_ id: Int, active: Bool) {
        if active { editingParameters.insert(id) }
        else { editingParameters.remove(id) }
    }

    func setParameter(_ parameter: ParameterDescriptor, normalized: Double) {
        setParameter(parameter, value: parameter.value(at: normalized))
    }

    func setParameter(_ parameter: ParameterDescriptor, value: Float) {
        guard canEditSound, parameter.accepts(value, for: instrument),
              parameters.contains(where: { $0.id == parameter.id }) else { return }
        values[parameter.id] = value
        nextParameterRevision &+= 1
        parameterRevisions[parameter.id] = nextParameterRevision
        if snapshot.state == .running {
            if pendingParameters[parameter.id] == nil { pendingParameterOrder.append(parameter.id) }
            pendingParameters[parameter.id] = value
            pendingControlTargets[parameter.id] = value
            flushParameter()
        }
    }

    private func clearControlIntent() {
        pendingParameters.removeAll()
        pendingParameterOrder.removeAll()
        pendingControlTargets.removeAll()
        acceptedParameterRevisions.removeAll()
        expectedParameterTokens.removeAll()
    }

    // Control delivery does not depend on the view's polling task. There is
    // one native call in flight and at most one latest pending value per ID.
    // FIFO admission between IDs prevents a busy slider starving other controls.
    private func flushParameter() {
        guard !terminating, !stopRequested, !parameterCommandInFlight,
              snapshot.state == .running, !pendingParameterOrder.isEmpty else { return }
        let id = pendingParameterOrder.removeFirst()
        guard let value = pendingParameters.removeValue(forKey: id),
              let revision = parameterRevisions[id] else { return }
        parameterCommandInFlight = true
        inFlightParameterID = id
        let commandEpoch = stateEpoch
        backend.setParameterTracked(id, value: value) { [weak self] token in
            Task { @MainActor in
                guard let self, !self.terminating else { return }
                self.parameterCommandInFlight = false
                self.inFlightParameterID = nil
                if self.stateEpoch == commandEpoch && !self.stopRequested {
                    if let token {
                        self.acceptedParameterRevisions[id] = revision
                        self.expectedParameterTokens[id] = token
                    } else {
                        if self.parameterRevisions[id] == revision {
                            self.pendingControlTargets.removeValue(forKey: id)
                            self.expectedParameterTokens.removeValue(forKey: id)
                        }
                        self.message = "The parameter update was refused; its value has not been applied."
                    }
                }
                self.flushParameter()
            }
        }
    }

    // A status poll observes application; it never gates command delivery.
    func poll() {
        guard !terminating else { return }
        guard !pollInFlight else { return }
        pollInFlight = true
        let requestedEpoch = stateEpoch
        let requestedRevisions = parameterRevisions
        let acceptedRevisions = acceptedParameterRevisions
        let expectedTokens = expectedParameterTokens
        backend.snapshot { [weak self] result in
            Task { @MainActor in
                guard let self, !self.terminating else { return }
                self.pollInFlight = false
                guard self.stateEpoch == requestedEpoch else { return }
                switch result {
                case .success(let state):
                    self.snapshot = state
                    if self.startAcknowledged { self.pendingStart = false }
                    if !state.state.active {
                        self.stopRequested = false
                        self.clearControlIntent()
                    }
                    if state.state == .running && state.renderer.instrument == self.instrument {
                        for parameter in self.visibleParameters {
                            let id = parameter.id
                            guard self.parameterRevisions[id] == requestedRevisions[id],
                                  self.pendingParameters[id] == nil, self.inFlightParameterID != id else { continue }
                            if let target = self.pendingControlTargets[id] {
                                guard acceptedRevisions[id] == self.parameterRevisions[id] else { continue }
                                if let token = expectedTokens[id], token > 0 {
                                    // Equal values alone cannot distinguish A→B→A.
                                    // This receipt must have reached the audio consumer.
                                    guard state.renderer.parameterRevisions.count == 12,
                                          state.renderer.parameterRevisions[id] >= token else { continue }
                                } else {
                                    let consumed = state.renderer.guiParameterValues.count == 12
                                        ? state.renderer.guiParameterValues[id] : state.renderer.value(for: id)
                                    guard consumed == target else { continue }
                                }
                                self.pendingControlTargets.removeValue(forKey: id)
                                self.expectedParameterTokens.removeValue(forKey: id)
                            }
                            if !self.editingParameters.contains(id),
                               let value = state.renderer.value(for: id), parameter.accepts(value, for: self.instrument) {
                                self.values[id] = value
                            }
                        }
                    }
                case .failure(let failure): self.message = failure.message
                }
            }
        }
    }

    private func resetVisualization() {
        visualizationEpoch &+= 1
        visualization = .empty
        visualizationMessage = ""
        visualizationHeld = false
        lastVisualizationRequest = nil
        // An older request still owns the single outstanding slot until its
        // completion arrives; resetting a session must not create a backlog.
    }

    func toggleVisualizationHold() {
        setVisualizationHeld(!visualizationHeld)
    }

    func setVisualizationHeld(_ held: Bool) {
        guard !terminating, held != visualizationHeld else { return }
        visualizationHeld = held
        visualizationEpoch &+= 1
        if !held {
            lastVisualizationRequest = nil
            pollVisualization()
        }
    }

    // Called by the view's regular tick. Monotonic throttling and a single
    // outstanding request bound analysis even when the backend is delayed.
    func pollVisualization() {
        guard !terminating, !pendingStart, !stopRequested, !visualizationHeld,
              snapshot.state == .running, !visualizationInFlight else { return }
        let now = visualizationNow()
        if let last = lastVisualizationRequest,
           now < last.advanced(by: .nanoseconds(66_666_667)) { return }
        lastVisualizationRequest = now
        visualizationInFlight = true
        let requestedEpoch = visualizationEpoch
        let requestedState = stateEpoch
        backend.visualization { [weak self] result in
            Task { @MainActor in
                guard let self else { return }
                self.visualizationInFlight = false
                guard !self.terminating, !self.pendingStart, !self.stopRequested,
                      !self.visualizationHeld, self.visualizationEpoch == requestedEpoch,
                      self.stateEpoch == requestedState, self.snapshot.state == .running else { return }
                switch result {
                case .success(let signal) where signal.valid:
                    if signal.available && self.visualization.available && signal.endFrame < self.visualization.endFrame { return }
                    self.visualization = signal
                    self.visualizationMessage = ""
                case .success:
                    self.visualizationMessage = "Signal analysis returned invalid data; the last display is retained."
                case .failure(let failure):
                    self.visualizationMessage = "Signal analysis: " + failure.message
                }
            }
        }
    }

    func shutdown(completion: @escaping @MainActor @Sendable () -> Void) {
        guard !terminating else { return }
        terminating = true
        visualizationEpoch &+= 1
        captureEpoch &+= 1
        preparedCapture = nil
        clearControlIntent()
        backend.shutdown { Task { @MainActor in completion() } }
    }

    func applyControllerMap(_ map: ConsoleControllerMap) {
        guard !active else { message = "Stop playback before loading a controller map."; return }
        if let reason = map.validationError { message = reason; return }
        controllerMap = map
        message = ""
    }

    func makePreset() -> ConsolePreset {
        ConsolePreset(schemaVersion: 2, instrument: instrument, channel: controllerMap.channel, cutoffCC: controllerMap.cutoffCC,
            resonanceCC: controllerMap.resonanceCC, envelopeCC: controllerMap.envelopeCC,
            parameters: values.map { ConsolePreset.Value(id: $0.key, value: $0.value) }.sorted { $0.id < $1.id })
    }

    func applyPreset(_ preset: ConsolePreset, name: String = "Loaded preset") {
        guard !active else { message = "Stop playback before loading a preset."; return }
        guard let migrated = preset.migrated(for: parameters), let selected = migrated.instrument else {
            message = "This preset has unsupported parameters, controller assignments or a different format version."
            return
        }
        stateEpoch &+= 1
        resetVisualization()
        clearControlIntent()
        editingParameters.removeAll()
        instrument = selected
        controllerMap = migrated.controllerMap
        values = Dictionary(uniqueKeysWithValues: migrated.parameters.map { ($0.id, $0.value) })
        loadedSoundValues = values
        soundName = name
        message = ""
    }

    func applyFactorySound(_ sound: FactorySound) {
        guard let preset = sound.preset(using: parameters) else { message = "This sound is not supported by the engine definitions."; return }
        // A sound choice preserves the player's controller/channel assignments.
        applyPreset(ConsolePreset(schemaVersion: 2, instrument: preset.instrument, channel: controllerMap.channel,
            cutoffCC: controllerMap.cutoffCC, resonanceCC: controllerMap.resonanceCC, envelopeCC: controllerMap.envelopeCC, parameters: preset.parameters), name: sound.rawValue)
    }

    func prepareCapture(completion: @escaping @MainActor @Sendable (Result<PreparedCapture, ConsoleFailure>) -> Void) {
        guard canExportCapture else {
            completion(.failure(ConsoleFailure(message: "Recent output is unavailable or an export is already open.")))
            return
        }
        captureBusy = true
        captureSaving = false
        captureEpoch &+= 1
        let requestedEpoch = captureEpoch
        captureMessage = "Copying recent engine output…"
        let request = CapturePreparationRequest(consoleBuild: BuildIdentity.consoleBundle(),
            requestedPreset: makePreset(), pendingTargets: pendingControlTargets)
        backend.prepareCapture(request) { [weak self] result in
            Task { @MainActor in
                guard let self else { return }
                guard !self.terminating, self.captureEpoch == requestedEpoch else {
                    completion(.failure(ConsoleFailure(message: "Capture preparation was cancelled.")))
                    return
                }
                switch result {
                case .success(let captured):
                    self.preparedCapture = captured
                    self.captureMessage = "Recent output is frozen. Choose where to save it."
                    completion(.success(captured))
                case .failure(let failure):
                    self.captureBusy = false
                    self.captureMessage = "Capture preparation failed: " + failure.message
                    completion(.failure(failure))
                }
            }
        }
    }

    func savePreparedCapture(_ captured: PreparedCapture, to url: URL) {
        guard captureBusy, !captureSaving, !terminating, preparedCapture?.id == captured.id else { return }
        captureSaving = true
        preparedCapture = nil
        captureMessage = "Saving frozen engine output…"
        let savingEpoch = captureEpoch
        captured.export(to: url) { [weak self] result in
            Task { @MainActor in
                guard let self, !self.terminating, self.captureEpoch == savingEpoch else { return }
                self.captureBusy = false
                self.captureSaving = false
                switch result {
                case .success(let exported):
                    self.captureMessage = "Saved \(exported.frames) frames to \(exported.wavPath) with debug metadata."
                case .failure(let failure):
                    self.captureMessage = "Capture export failed: " + failure.message
                }
            }
        }
    }

    func cancelPreparedCapture() {
        guard captureBusy, !captureSaving else { return }
        captureEpoch &+= 1
        preparedCapture = nil
        captureBusy = false
        captureMessage = "Capture cancelled."
    }

    func report(_ failure: String) { message = failure }
}
