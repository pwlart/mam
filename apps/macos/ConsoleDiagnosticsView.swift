import SwiftUI

struct ConsoleInspectorView: View {
    @ObservedObject var model: ConsoleModel
    let consoleBuild: BuildIdentity
    @Binding var parameterID: Int

    var body: some View {
        ConsoleCard("Inspector") {
            if !model.displayedError.isEmpty {
                Text(model.displayedError).font(.callout).foregroundStyle(.orange).textSelection(.enabled)
            }
            if !model.captureMessage.isEmpty {
                Text(model.captureMessage).font(.callout).textSelection(.enabled)
            }
            Picker("Control", selection: $parameterID) {
                ForEach(model.visibleParameters) { Text($0.name).tag($0.id) }
            }
            .onChange(of: model.instrument, initial: true) {
                if !model.visibleParameters.contains(where: { $0.id == parameterID }) { parameterID = 0 }
            }
            if let param = model.visibleParameters.first(where: { $0.id == parameterID }) {
                let pending = model.pendingControlTargets[parameterID]
                LabeledContent("Requested", value: param.formatted(pending ?? model.values[parameterID] ?? param.defaultValue))
                LabeledContent("Core target", value: model.snapshot.renderer.value(for: parameterID).map(param.formatted) ?? "—")
                if pending != nil { Label("Awaiting core receipt", systemImage: "clock") }
                if param.choices.isEmpty {
                    LabeledContent("Range", value: param.formatted(param.minimum) + " … " + param.formatted(param.maximum))
                }
            }
            Divider()
            LabeledContent("Audio format", value: model.snapshot.sampleRateHz > 0
                ? String(format: "%.1f kHz · %u frames", model.snapshot.sampleRateHz / 1000, model.snapshot.bufferFrames) : "—")
            let voice = model.snapshot.renderer
            Grid(alignment: .leading, horizontalSpacing: 16, verticalSpacing: 6) {
                metric("Notes started", voice.notesStarted)
                metric("Held keys", UInt64(max(0, voice.heldKeys)))
                metric("Voice steals", voice.stolenVoices)
                metric("Lost MIDI messages", voice.droppedMessages)
                metric("Lost input chunks", voice.droppedInputChunks)
                metric("Render faults", voice.faults)
            }
            Divider()
            identity("Console", consoleBuild)
            if let core = model.coreBuild {
                identity("Core", core)
                if core.gitRevision != consoleBuild.gitRevision || core.version != consoleBuild.version {
                    Label("Build identities differ", systemImage: "exclamationmark.triangle").foregroundStyle(.orange)
                }
            }
        }
        .font(.callout)
    }

    private func metric(_ name: String, _ value: UInt64) -> some View {
        GridRow { Text(name); Text(value.formatted()).monospacedDigit() }
    }

    private func identity(_ component: String, _ build: BuildIdentity) -> some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(component + "  " + build.label).bold()
            Text(build.gitRevision).font(.caption.monospaced())
            Text([build.compilerID, build.compilerVersion].compactMap { $0 }.joined(separator: " "))
                .font(.caption).foregroundStyle(.secondary)
        }.textSelection(.enabled)
    }
}
