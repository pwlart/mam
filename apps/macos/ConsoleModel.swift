import Foundation
import SwiftUI

@MainActor
final class ConsoleModel: ObservableObject {
    @Published private(set) var inventory: ConsoleInventory?
    @Published private(set) var selection: DeviceSelection
    @Published private(set) var snapshot = EngineSnapshot()
    @Published private(set) var parameters: [ParameterDescriptor] = []
    @Published private(set) var values: [Int: Float] = [:]
    @Published private(set) var refreshing = false
    @Published private(set) var pendingStart = false
    @Published private(set) var terminating = false
    @Published private(set) var message = ""
    @Published private(set) var inventoryMessage = ""
    @Published var presetBusy = false
    @Published var channel = 1
    @Published var cutoffCC = 74
    @Published var resonanceCC = 71
    @Published var envelopeCC = 1
    private let backend: any ConsoleBackend
    private let preferences: ConsolePreferences
    private var pollInFlight = false
    private var startedLoading = false
    private var editingParameters = Set<Int>()
    private var pendingParameters: [Int: Float] = [:]
    private var parameterCommandInFlight = false
    private var stateEpoch: UInt64 = 0
    private var startAcknowledged = false

    init(backend: any ConsoleBackend, defaults: any PreferencesStore = UserDefaults.standard) {
        self.backend = backend
        self.preferences = ConsolePreferences(defaults: defaults)
        self.selection = preferences.loadSelection()
    }

    var active: Bool { snapshot.state.active || pendingStart || terminating }
    var canStart: Bool {
        !active && !refreshing && snapshot.restartAllowed && (1...16).contains(channel) &&
        makePreset().valid(for: parameters) && validControlMap &&
        inventory.map { selection.canStart(in: $0) } == true
    }
    var validControlMap: Bool {
        let controls = [cutoffCC, resonanceCC, envelopeCC]
        return controls.allSatisfy { (0..<120).contains($0) && $0 != 64 } && Set(controls).count == 3
    }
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
                    self.parameters = catalog.parameters.sorted { $0.id < $1.id }
                    self.values = Dictionary(uniqueKeysWithValues: catalog.parameters.map { ($0.id, $0.defaultValue) })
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

    func start() {
        guard canStart, let inventory, let output = inventory.output(for: selection.audioUID),
              let input = inventory.input(for: selection.midiID), let gain = values[3],
              let cutoff = values[0], let resonance = values[1], let envelope = values[2] else { return }
        pendingStart = true
        startAcknowledged = false
        stateEpoch &+= 1
        message = ""
        snapshot.error = ""
        editingParameters.removeAll()
        pendingParameters.removeAll()
        preferences.save(selection)
        let request = SessionRequest(outputID: output.id, outputUID: output.uid, sourceID: input.uniqueID, channel: UInt8(channel),
            gainDB: gain, cutoffCC: UInt8(cutoffCC), resonanceCC: UInt8(resonanceCC), envelopeCC: UInt8(envelopeCC),
            cutoffHz: cutoff, resonance: resonance, envelopeMod: envelope)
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

    func stop() { guard active else { return }; pendingParameters.removeAll(); backend.stop() }
    func panic() { guard snapshot.state == .running else { return }; backend.panic() }

    func setEditing(_ id: Int, active: Bool) {
        if active { editingParameters.insert(id) }
        else { editingParameters.remove(id) }
    }

    func setParameter(_ parameter: ParameterDescriptor, normalized: Double) {
        let value = parameter.value(at: normalized)
        values[parameter.id] = value
        if snapshot.state == .running { pendingParameters[parameter.id] = value }
    }

    // One poll and one bounded parameter batch can be in flight. Fast slider
    // gestures coalesce on the UI thread; note events never use this path.
    func poll() {
        guard !terminating else { return }
        if !parameterCommandInFlight, snapshot.state == .running,
           let id = pendingParameters.keys.sorted().first, let value = pendingParameters.removeValue(forKey: id) {
            parameterCommandInFlight = true
            backend.setParameter(id, value: value) { [weak self] accepted in
                Task { @MainActor in
                    guard let self, !self.terminating else { return }
                    self.parameterCommandInFlight = false
                    if !accepted { self.message = "The parameter update was refused; its value has not been applied." }
                }
            }
        }
        guard !pollInFlight else { return }
        pollInFlight = true
        let requestedEpoch = stateEpoch
        backend.snapshot { [weak self] result in
            Task { @MainActor in
                guard let self, !self.terminating else { return }
                self.pollInFlight = false
                guard self.stateEpoch == requestedEpoch else { return }
                switch result {
                case .success(let state):
                    self.snapshot = state
                    if self.startAcknowledged { self.pendingStart = false }
                    if state.state == .running {
                        for parameter in self.parameters where !self.parameterCommandInFlight && !self.editingParameters.contains(parameter.id) && self.pendingParameters[parameter.id] == nil {
                            if let value = state.renderer.value(for: parameter.id), value.isFinite,
                               (parameter.minimum...parameter.maximum).contains(value) { self.values[parameter.id] = value }
                        }
                    }
                case .failure(let failure): self.message = failure.message
                }
            }
        }
    }

    func shutdown(completion: @escaping @MainActor @Sendable () -> Void) {
        guard !terminating else { return }
        terminating = true
        pendingParameters.removeAll()
        backend.shutdown { Task { @MainActor in completion() } }
    }

    func makePreset() -> ConsolePreset {
        ConsolePreset(schemaVersion: 1, channel: channel, cutoffCC: cutoffCC,
            resonanceCC: resonanceCC, envelopeCC: envelopeCC,
            parameters: values.map { ConsolePreset.Value(id: $0.key, value: $0.value) }.sorted { $0.id < $1.id })
    }

    func applyPreset(_ preset: ConsolePreset) {
        guard !active else { message = "Stop playback before loading a preset."; return }
        guard preset.valid(for: parameters) else {
            message = "This preset has unsupported parameters, controller assignments or a different format version."
            return
        }
        channel = preset.channel
        cutoffCC = preset.cutoffCC
        resonanceCC = preset.resonanceCC
        envelopeCC = preset.envelopeCC
        values = Dictionary(uniqueKeysWithValues: preset.parameters.map { ($0.id, $0.value) })
        message = ""
    }

    func report(_ failure: String) { message = failure }
}
