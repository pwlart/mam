import SwiftUI

struct ConsoleCaptureView: View {
    @ObservedObject var model: ConsoleModel

    var body: some View {
        HStack {
            Label(String(format: "Audio history  %.1f / 10 s", model.snapshot.capture.seconds),
                  systemImage: "waveform.path")
                .font(.caption.monospacedDigit())
            Spacer()
            if model.captureBusy { ProgressView().controlSize(.small) }
            Button("Export WAV + debug…") { ConsoleFileActions.exportCapture(for: model) }
                .disabled(!model.canExportCapture)
                .help("Freeze the last ten seconds of stereo Float32 output before choosing a file")
        }
        if model.snapshot.capture.faulted {
            Text("Audio capture stopped. Retained audio is available for export.")
                .font(.caption).foregroundStyle(.orange)
        }
        if !model.captureMessage.isEmpty {
            Text(model.captureMessage).font(.caption).textSelection(.enabled).lineLimit(2)
                .help(model.captureMessage)
        }
    }
}
