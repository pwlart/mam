import SwiftUI

struct ConsoleConnectionsView: View {
    @ObservedObject var model: ConsoleModel

    var body: some View {
        ConsoleCard("Connections") {
            VStack(alignment: .leading, spacing: 18) {
                VStack(alignment: .leading, spacing: 6) {
                    Text("Audio output").font(.caption).foregroundStyle(.secondary)
                    Picker("Audio output", selection: Binding(get: { model.selection.audioUID ?? "" }, set: model.selectAudio)) {
                        Text("Choose an output…").tag("")
                        if let uid = model.selection.audioUID, model.inventory?.output(for: uid) == nil {
                            Text(model.refreshing ? "Refreshing output…" : model.inventory?.audio.available == false ? "Audio service unavailable" : "Saved output unavailable").tag(uid)
                        }
                        ForEach(Array((model.inventory?.outputs ?? []).enumerated()), id: \.offset) { _, output in
                            Text(output.name).tag(output.uid)
                        }
                    }.labelsHidden().disabled(model.active || model.refreshing)
                }
                VStack(alignment: .leading, spacing: 6) {
                    Text("MIDI input").font(.caption).foregroundStyle(.secondary)
                    Picker("MIDI input", selection: Binding(get: { model.selection.midiID ?? 0 }, set: model.selectMIDI)) {
                        Text("Choose an input…").tag(Int32(0))
                        if let id = model.selection.midiID, model.inventory?.input(for: id) == nil {
                            Text(model.refreshing ? "Refreshing input…" : model.inventory?.midi.available == false ? "MIDI service unavailable" : "Saved input unavailable").tag(id)
                        }
                        ForEach(Array((model.inventory?.inputs ?? []).enumerated()), id: \.offset) { _, input in
                            Text(input.displayName).tag(input.uniqueID)
                        }
                    }.labelsHidden().disabled(model.active || model.refreshing)
                    if let id = model.selection.midiID {
                        Text(verbatim: "Source ID: " + String(id))
                            .font(.system(size: 10, design: .monospaced)).foregroundStyle(.secondary)
                            .textSelection(.enabled)
                    }
                }
                HStack {
                    Button(action: model.refresh) { Label("Refresh", systemImage: "arrow.clockwise") }
                        .disabled(model.active || model.refreshing)
                    if model.refreshing { ProgressView().controlSize(.small) }
                    Spacer()
                }
                Text("Select your interface and keyboard input. Start with the interface volume low. Playback starts only when you press Start.")
                    .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                if !model.connectionGuidance.isEmpty {
                    Label {
                        Text(model.connectionGuidance).fixedSize(horizontal: false, vertical: true)
                    } icon: { Image(systemName: "cable.connector") }
                    .font(.caption).foregroundStyle(ConsoleStyle.blue)
                }
            }
        }
    }
}

struct ConsoleMappingView: View {
    @ObservedObject var model: ConsoleModel

    var body: some View {
        ConsoleCard("Controller mapping") {
            VStack(alignment: .leading, spacing: 12) {
                Stepper("MIDI channel  \(model.controllerMap.channel)", value: $model.controllerMap.channel, in: 1...16)
                Divider()
                Stepper("Cutoff  CC \(model.controllerMap.cutoffCC)", value: $model.controllerMap.cutoffCC, in: 0...119)
                Stepper("Resonance  CC \(model.controllerMap.resonanceCC)", value: $model.controllerMap.resonanceCC, in: 0...119)
                Stepper("Envelope  CC \(model.controllerMap.envelopeCC)", value: $model.controllerMap.envelopeCC, in: 0...119)
                if let problem = model.controllerMap.validationError {
                    Text(problem).foregroundStyle(.orange).font(.caption)
                } else {
                    Text("Sustain CC64 · Pitch ±2 semitones\nMappings apply to the next session.")
                        .font(.caption).foregroundStyle(.secondary)
                }
                HStack {
                    Button("Load map…") { ConsoleFileActions.loadMap(for: model) }
                    Button("Save map…") { ConsoleFileActions.saveMap(for: model) }
                        .disabled(model.controllerMap.validationError != nil)
                }
            }
            .font(.system(size: 12, design: .monospaced))
            .disabled(model.active || model.fileOperation != .idle)
        }
    }
}
