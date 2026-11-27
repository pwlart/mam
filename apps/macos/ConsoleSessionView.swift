import SwiftUI

struct ConsoleSessionView: View {
    @ObservedObject var model: ConsoleModel
    let showConnections: () -> Void

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack(spacing: 14) {
                VStack(alignment: .leading, spacing: 4) {
                    Text(model.terminating ? "Closing…" : model.pendingStart ? "Preparing…" : model.snapshot.state.label)
                        .font(.headline.monospaced())
                    Text(model.soundLabel).font(.caption).lineLimit(1).truncationMode(.middle)
                        .help(model.soundLabel)
                }
                Button(action: model.start) { Label("Start", systemImage: "play.fill") }
                    .buttonStyle(.borderedProminent).tint(ConsoleStyle.pink)
                    .disabled(!model.canStart).keyboardShortcut(.space, modifiers: [])
                Button(action: model.stop) { Label("Stop", systemImage: "stop.fill") }
                    .disabled(!model.active || model.terminating).keyboardShortcut(".", modifiers: .command)
                Button(action: model.panic) { Label("Panic", systemImage: "speaker.slash.fill") }
                    .disabled(model.snapshot.state != .running || model.terminating)
                    .keyboardShortcut(.escape, modifiers: [])
                    .help("Release held and sustained notes while the session continues")
                Spacer(minLength: 0)
                if let output = model.visibleParameters.first(where: { $0.id == 3 }) {
                    ConsoleParameterControl(model: model, parameter: output).frame(width: 140)
                }
                VStack(spacing: 4) {
                    LEDMeter(label: "L", amplitude: model.snapshot.state == .running ? model.snapshot.renderer.meterLeft : 0)
                    LEDMeter(label: "R", amplitude: model.snapshot.state == .running ? model.snapshot.renderer.meterRight : 0)
                }.frame(width: 152).help("Recent stereo sample peaks in dBFS")
            }
            HStack {
                Button(action: showConnections) { Label("Connections", systemImage: "cable.connector") }
                Text(routeSummary).lineLimit(1).truncationMode(.middle).help(routeSummary)
                Spacer()
                Text("MIDI in  \(model.snapshot.renderer.messages)").monospacedDigit()
            }.font(.caption)
            if !model.validControlMap {
                Label("Choose distinct controller numbers in MIDI. CC64 is reserved for sustain.", systemImage: "exclamationmark.triangle")
                    .font(.callout).foregroundStyle(.orange)
            }
            if !model.snapshot.restartAllowed {
                Label("Quit and reopen MAM to finish session cleanup.", systemImage: "exclamationmark.triangle")
                    .font(.callout).foregroundStyle(.orange)
            }
            if !model.displayedError.isEmpty {
                Label(model.displayedError, systemImage: "exclamationmark.triangle.fill")
                    .lineLimit(2).font(.callout).foregroundStyle(.orange).textSelection(.enabled)
                    .help(model.displayedError)
            }
        }
        .padding(12).background(ConsoleStyle.panel, in: RoundedRectangle(cornerRadius: 8))
    }

    private var routeSummary: String {
        let input = model.inventory?.input(for: model.selection.midiID)?.displayName ?? "Select MIDI input"
        let output = model.inventory?.output(for: model.selection.audioUID)?.name ?? "Select audio output"
        return "\(input) · Ch \(model.channel) → \(output)"
    }
}
