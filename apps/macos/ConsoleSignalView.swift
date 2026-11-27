import SwiftUI

struct ConsoleSignalView: View {
    @ObservedObject var model: ConsoleModel

    var body: some View {
        ConsoleCard("05", "Signal") {
            HStack(alignment: .center, spacing: 24) {
                VStack(alignment: .leading, spacing: 6) {
                    Text(noteName(model.snapshot.renderer.activeNote)).font(.system(size: 32, weight: .medium, design: .monospaced)).foregroundStyle(ConsoleStyle.blue)
                    Text(model.snapshot.renderer.sustain ? "SUSTAIN ON" : "\(model.snapshot.state == .running ? model.snapshot.renderer.activeVoices : 0) / \(model.selectedInstrument?.voices ?? 1) VOICES")
                        .font(.system(size: 9, design: .monospaced)).foregroundStyle(.secondary)
                }.frame(width: 86, alignment: .leading)
                VStack(spacing: 8) {
                    LEDMeter(label: "L", amplitude: model.snapshot.state == .running ? model.snapshot.renderer.meterLeft : 0)
                    LEDMeter(label: "R", amplitude: model.snapshot.state == .running ? model.snapshot.renderer.meterRight : 0)
                    HStack {
                        Text("−60"); Spacer(); Text("−30"); Spacer(); Text("0 dBFS")
                    }.font(.system(size: 9, design: .monospaced)).foregroundStyle(.secondary)
                }
            }
            LiveSignalVisualization(snapshot: model.visualization,
                held: model.visualizationHeld, running: model.snapshot.state == .running,
                message: model.visualizationMessage, setHeld: model.setVisualizationHeld)
        }
    }

    private func noteName(_ note: Int) -> String {
        guard (0...127).contains(note) else { return "—" }
        return ["C", "C♯", "D", "D♯", "E", "F", "F♯", "G", "G♯", "A", "A♯", "B"][note % 12] + String(note / 12 - 1)
    }
}

private struct LEDMeter: View {
    let label: String
    let amplitude: Float
    private var decibels: Double { amplitude.isFinite && amplitude > 0 ? max(-60, 20 * log10(Double(amplitude))) : -60 }
    var body: some View {
        HStack(spacing: 6) {
            Text(label).font(.system(size: 10, design: .monospaced)).foregroundStyle(.secondary)
            HStack(spacing: 2) {
                ForEach(0..<36) { index in
                    let lit = Double(index) / 36 < (decibels + 60) / 60
                    RoundedRectangle(cornerRadius: 1)
                        .fill((index >= 33 ? Color.red : index >= 28 ? Color.orange : ConsoleStyle.blue).opacity(lit ? 1 : 0.12))
                }
            }.frame(height: 12)
            Text(decibels <= -60 ? "−∞" : String(format: "%.1f", decibels))
                .font(.system(size: 10, design: .monospaced)).frame(width: 36, alignment: .trailing)
                .foregroundStyle(decibels >= 0 ? Color.red : .secondary)
        }
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("\(label) output")
        .accessibilityValue(decibels <= -60 ? "Silent" : String(format: "%.1f dBFS", decibels))
    }
}
