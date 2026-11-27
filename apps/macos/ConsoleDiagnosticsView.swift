import SwiftUI

struct ConsoleDiagnosticsView: View {
    @ObservedObject var model: ConsoleModel

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            if !model.displayedError.isEmpty {
                Label {
                    Text(model.displayedError).fixedSize(horizontal: false, vertical: true).textSelection(.enabled)
                } icon: { Image(systemName: "exclamationmark.triangle.fill") }
                .font(.callout).foregroundStyle(.orange)
            }
            HStack(spacing: 24) {
                metric("MIDI messages", model.snapshot.renderer.messages)
                metric("Notes", model.snapshot.renderer.notesStarted)
                metric("Held", UInt64(max(0, model.snapshot.renderer.heldKeys)))
                metric("Voice steals", model.snapshot.renderer.stolenVoices)
                metric("Lost messages", model.snapshot.renderer.droppedMessages)
                metric("Lost chunks", model.snapshot.renderer.droppedInputChunks)
                metric("Render faults", model.snapshot.renderer.faults)
                Spacer(minLength: 0)
            }
            Text("Meters show recent block peaks. Buffer size is a device setting, not a measured latency.")
                .font(.caption2).foregroundStyle(.secondary)
        }
    }

    private func metric(_ label: String, _ value: UInt64) -> some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(label).font(.system(size: 9)).foregroundStyle(.secondary)
            Text(value.formatted()).font(.system(size: 12, design: .monospaced))
        }
    }
}
