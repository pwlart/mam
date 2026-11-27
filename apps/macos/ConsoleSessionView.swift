import SwiftUI

struct ConsoleSessionView: View {
    @ObservedObject var model: ConsoleModel

    var body: some View {
        ConsoleCard("03", "Session") {
            VStack(alignment: .leading, spacing: 16) {
                HStack {
                    Circle().fill(stateColor).frame(width: 8, height: 8)
                    Text(model.terminating ? "Closing session…" : model.pendingStart ? "Preparing…" : model.snapshot.state.label)
                        .font(.system(size: 13, weight: .semibold, design: .monospaced))
                    Spacer()
                    if model.snapshot.sampleRateHz > 0 {
                        Text(String(format: "%.1f kHz  /  %u frames", model.snapshot.sampleRateHz / 1000, model.snapshot.bufferFrames))
                            .font(.system(size: 11, design: .monospaced)).foregroundStyle(.secondary)
                    }
                }
                HStack(spacing: 10) {
                    Button(action: model.start) { Label("Start", systemImage: "play.fill").frame(minWidth: 62) }
                        .buttonStyle(.borderedProminent).tint(model.canStart ? ConsoleStyle.pink : Color.gray)
                        .disabled(!model.canStart).opacity(model.canStart ? 1 : 0.45)
                        .keyboardShortcut(.space, modifiers: [])
                    Button(action: model.stop) { Label("Stop", systemImage: "stop.fill").frame(minWidth: 62) }
                        .disabled(!model.active || model.terminating).keyboardShortcut(".", modifiers: .command)
                    Spacer()
                    Button(action: model.panic) { Label("Panic", systemImage: "speaker.slash.fill") }
                        .disabled(model.snapshot.state != .running || model.terminating)
                        .keyboardShortcut(.escape, modifiers: [])
                        .help("Clear held and sustained notes without ending the session")
                }.controlSize(.large)
                if !model.snapshot.restartAllowed {
                    Label("Cleanup could not finish safely. Quit and reopen MAM before another session.", systemImage: "exclamationmark.triangle")
                        .font(.caption).foregroundStyle(.orange)
                }
            }
        }
    }

    private var stateColor: Color {
        switch model.snapshot.state {
        case .running: .green
        case .failed: .orange
        case .preparing, .stopping: ConsoleStyle.blue
        default: .secondary
        }
    }
}
