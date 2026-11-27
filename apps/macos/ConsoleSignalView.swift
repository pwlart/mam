import SwiftUI

struct ConsoleSignalView: View {
    @ObservedObject var model: ConsoleModel

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            LiveSignalVisualization(snapshot: model.visualization,
                held: model.visualizationHeld, running: model.snapshot.state == .running,
                message: model.visualizationMessage, setHeld: model.setVisualizationHeld)
            Divider()
            ConsoleCaptureView(model: model)
        }
        .padding(12)
        .background(ConsoleStyle.panel, in: RoundedRectangle(cornerRadius: 8))
    }
}

struct LEDMeter: View {
    let label: String
    let amplitude: Float
    private var decibels: Double { amplitude.isFinite && amplitude > 0 ? max(-60, 20 * log10(Double(amplitude))) : -60 }
    var body: some View {
        HStack(spacing: 6) {
            Text(label).font(.system(size: 10, design: .monospaced)).foregroundStyle(.secondary)
            HStack(spacing: 1) {
                ForEach(0..<24) { index in
                    let lit = Double(index) / 24 < (decibels + 60) / 60
                    RoundedRectangle(cornerRadius: 1)
                        .fill((index >= 22 ? Color.red : index >= 19 ? Color.orange : ConsoleStyle.blue).opacity(lit ? 1 : 0.12))
                }
            }.frame(height: 7)
            Text(decibels <= -60 ? "−∞" : String(format: "%.1f", decibels))
                .font(.system(size: 10, design: .monospaced)).frame(width: 36, alignment: .trailing)
                .foregroundStyle(decibels >= 0 ? Color.red : .secondary)
        }
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("\(label) output")
        .accessibilityValue(decibels <= -60 ? "Silent" : String(format: "%.1f dBFS", decibels))
    }
}
