import SwiftUI

struct ConsoleCaptureView: View {
    @ObservedObject var model: ConsoleModel
    let consoleBuild: BuildIdentity

    var body: some View {
        ConsoleCard("06", "Audio history") {
            HStack {
                VStack(alignment: .leading, spacing: 5) {
                    Text(String(format: "%.1f s available · Float32 stereo", model.snapshot.capture.seconds))
                        .font(.system(size: 12, design: .monospaced))
                    Text("Rolling last 10 seconds of MAM output. Retained after Stop; a new Start clears it.")
                        .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                }
                Spacer()
                Button("Export WAV + debug…", action: { ConsoleFileActions.exportCapture(for: model) }).disabled(!model.canExportCapture)
                if model.captureBusy { ProgressView().controlSize(.small) }
            }
            if model.snapshot.capture.faulted {
                Text("Audio history stopped capturing. The retained audio can still be exported; playback is independent.")
                    .font(.caption).foregroundStyle(.orange)
            }
            if !model.captureMessage.isEmpty {
                Text(model.captureMessage).font(.caption).textSelection(.enabled)
                    .fixedSize(horizontal: false, vertical: true)
            }
            DisclosureGroup("Control diagnostics") {
                VStack(alignment: .leading, spacing: 8) {
                    ForEach(model.visibleParameters) { parameter in
                        HStack {
                            Text(parameter.name).frame(width: 78, alignment: .leading)
                            Text("Requested " + parameter.formatted(model.pendingControlTargets[parameter.id] ?? model.values[parameter.id] ?? parameter.defaultValue))
                            Spacer()
                            Text("Core " + (model.snapshot.renderer.value(for: parameter.id).map(parameter.formatted) ?? "—"))
                                .foregroundStyle(model.pendingControlTargets[parameter.id] == nil ? ConsoleStyle.blue : .orange)
                        }
                        .font(.system(size: 10, design: .monospaced))
                    }
                    Text("Core values are callback-consumed targets. MIDI can override filter targets; smoothing and envelope stages affect when a change is heard.")
                        .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                    Text("Console commit: " + consoleBuild.gitRevision)
                    Text("Core commit: " + (model.coreBuild?.gitRevision ?? "unknown"))
                }
                .textSelection(.enabled)
            }
            if let core = model.coreBuild,
               core.gitRevision != consoleBuild.gitRevision || core.version != consoleBuild.version {
                Text("Console and core build identities differ.").font(.caption).foregroundStyle(.orange)
            }
        }
    }
}
