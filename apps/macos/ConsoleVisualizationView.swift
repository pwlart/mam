import SwiftUI

@MainActor
private final class WaveformDisplaySettings: ObservableObject {
    // nil selects bounded visual autoscaling; stored PCM is never changed.
    @Published var fixedZoom: Double?
    @Published var automaticScale = WaveformAutoScale()
}

// Presentation only. Native analysis observes generated output; no view state
// changes the sound, output gain, capture history or hardware configuration.
struct LiveSignalVisualization: View {
    let snapshot: LiveVisualizationSnapshot
    let held: Bool
    let running: Bool
    let message: String
    let setHeld: (Bool) -> Void
    @StateObject private var display = WaveformDisplaySettings()
    private var waveformZoom: Double { display.fixedZoom ?? display.automaticScale.zoom(for: snapshot) }

    private let blue = Color(red: 0.18, green: 0.70, blue: 0.96)
    private let pink = Color(red: 0.93, green: 0.22, blue: 0.65)
    private let floorDB: Double = -90

    private var state: String {
        if held { return "HELD" }
        if !snapshot.available { return running ? "WAITING FOR AUDIO" : "READY" }
        return running ? "LIVE" : "LAST FRAME"
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Divider()
            HStack {
                Label("WAVEFORM", systemImage: "waveform")
                    .font(.system(size: 10, weight: .semibold, design: .monospaced)).tracking(1)
                Spacer()
                Text(state).font(.system(size: 10, weight: .semibold, design: .monospaced))
                    .foregroundStyle(held ? .orange : running ? .green : .secondary)
                HStack(spacing: 3) {
                    displayModeButton("Live", systemImage: "waveform", selected: !held, color: .green) {
                        setHeld(false)
                    }
                    .help("Follow current audio automatically. Each new session starts in Live mode.")
                    displayModeButton("Hold", systemImage: "pause.fill", selected: held, color: .orange) {
                        setHeld(true)
                    }
                    .disabled(!snapshot.available && !held)
                    .help("Freeze only the display; audio continues playing")
                }
            }
            waveform.frame(height: 98)
                .background(.black.opacity(0.23), in: RoundedRectangle(cornerRadius: 4))
                .accessibilityLabel("Stereo waveform")
                .accessibilityValue(snapshot.available ? "Latest \(Int((snapshot.waveformSeconds * 1000).rounded())) milliseconds, display zoom \(Int(waveformZoom)) times. \(state)." : "Waiting for generated audio")
            HStack {
                Text("L").foregroundStyle(blue)
                Text("R").foregroundStyle(pink)
                Text(String(format: "%.0f ms · ±%.4g", snapshot.available ? snapshot.waveformSeconds * 1000 : 80.0, 1 / waveformZoom))
                Spacer()
                Text("Zoom")
                HStack(spacing: 2) {
                    Button("Auto") { display.fixedZoom = nil }
                        .buttonStyle(.plain).padding(.horizontal, 7).padding(.vertical, 4)
                        .foregroundStyle(display.fixedZoom == nil ? blue : .secondary)
                        .background(.white.opacity(display.fixedZoom == nil ? 0.12 : 0.04), in: RoundedRectangle(cornerRadius: 3))
                        .accessibilityLabel("Automatic waveform zoom")
                        .accessibilityValue(display.fixedZoom == nil ? "Selected" : "Not selected")
                    ForEach([1.0, 4.0, 16.0], id: \.self) { factor in
                        Button("\(Int(factor))×") { display.fixedZoom = factor }
                            .buttonStyle(.plain).padding(.horizontal, 7).padding(.vertical, 4)
                            .foregroundStyle(display.fixedZoom == factor ? blue : .secondary)
                            .background(.white.opacity(display.fixedZoom == factor ? 0.12 : 0.04), in: RoundedRectangle(cornerRadius: 3))
                            .accessibilityLabel("Waveform zoom \(Int(factor)) times")
                            .accessibilityValue(display.fixedZoom == factor ? "Selected" : "Not selected")
                    }
                }.help("Visual magnification only; audio and spectrum levels stay unchanged")
            }
            .font(.system(size: 9, design: .monospaced)).foregroundStyle(.secondary)
            HStack {
                if snapshot.available {
                    Text(String(format: "Audio position %.2f s", snapshot.audioSeconds))
                        .monospacedDigit()
                        .accessibilityLabel("Displayed audio position")
                        .accessibilityValue(String(format: "%.2f seconds", snapshot.audioSeconds))
                    Spacer()
                    Text(snapshot.waveformPeak > 0
                         ? String(format: "Peak %.1f dBFS", 20 * log10(Double(snapshot.waveformPeak))) : "Silent output")
                    if display.fixedZoom == nil {
                        Text(String(format: "Auto %.1f×", waveformZoom))
                    }
                } else {
                    Text(running ? "Waiting for the first audio frame…" : "Live is selected. Press Start, then play a MIDI note.")
                }
            }
            .font(.system(size: 10, design: .monospaced)).foregroundStyle(.secondary)
            if waveformClipped {
                Text("Peaks exceed the display range; reduce waveform zoom to see them.")
                    .font(.system(size: 9, design: .monospaced)).foregroundStyle(.orange)
            }

            HStack {
                Text("20-BAND SPECTRUM")
                    .font(.system(size: 10, weight: .semibold, design: .monospaced)).tracking(1)
                Spacer()
                Text("RMS · dBFS").font(.system(size: 9, design: .monospaced)).foregroundStyle(.secondary)
            }
            spectrum.frame(height: 144)
                .background(.black.opacity(0.23), in: RoundedRectangle(cornerRadius: 4))
                .accessibilityLabel("20-band frequency spectrum")
                .accessibilityValue(spectrumSummary)
            Text("20 Hz–20 kHz · stereo energy · display only")
                .font(.system(size: 9, design: .monospaced)).foregroundStyle(.secondary)
            if !message.isEmpty {
                Text(message).font(.caption).foregroundStyle(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
            }
        }
        .onChange(of: snapshot.endFrame, initial: true) { _, _ in
            display.automaticScale.observe(snapshot)
        }
    }

    private func displayModeButton(_ title: String, systemImage: String, selected: Bool,
                                   color: Color, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Label(title, systemImage: systemImage)
                .font(.system(size: 11, weight: selected ? .semibold : .regular))
                .padding(.horizontal, 9).padding(.vertical, 5)
                .foregroundStyle(selected ? color : .secondary)
                .background(selected ? color.opacity(0.16) : .white.opacity(0.04),
                            in: RoundedRectangle(cornerRadius: 4))
        }
        .buttonStyle(.plain)
        .accessibilityLabel(title + " display")
        .accessibilityValue(selected ? "Selected" : "Not selected")
    }

    private var waveform: some View {
        Canvas { context, size in
            let inset: CGFloat = 8
            let width = max(1, size.width - inset * 2)
            let laneHeight = (size.height - inset * 2) / 2
            for lane in 0..<2 {
                let center = inset + laneHeight * (CGFloat(lane) + 0.5)
                let amplitude = laneHeight * 0.42
                var grid = Path()
                for level in [-1.0, 0, 1.0] {
                    let y = center - CGFloat(level) * amplitude
                    grid.move(to: CGPoint(x: inset, y: y))
                    grid.addLine(to: CGPoint(x: size.width - inset, y: y))
                }
                context.stroke(grid, with: .color(.white.opacity(0.09)), lineWidth: 0.5)
                let columns = lane == 0 ? snapshot.waveformLeft : snapshot.waveformRight
                guard snapshot.available, !columns.isEmpty else { continue }
                var signal = Path()
                var centerline = Path()
                for (index, column) in columns.enumerated() {
                    let x = inset + width * (CGFloat(index) + 0.5) / CGFloat(columns.count)
                    let top = center - CGFloat(min(1, max(-1, Double(column.max) * waveformZoom))) * amplitude
                    let bottom = center - CGFloat(min(1, max(-1, Double(column.min) * waveformZoom))) * amplitude
                    signal.move(to: CGPoint(x: x, y: top))
                    signal.addLine(to: CGPoint(x: x, y: max(top + 0.6, bottom)))
                    let midpoint = CGPoint(x: x, y: (top + bottom) / 2)
                    if index == 0 { centerline.move(to: midpoint) }
                    else { centerline.addLine(to: midpoint) }
                }
                context.stroke(signal, with: .color(lane == 0 ? blue : pink), lineWidth: 1)
                context.stroke(centerline, with: .color((lane == 0 ? blue : pink).opacity(0.5)), lineWidth: 0.65)
            }
        }
    }

    private var spectrum: some View {
        Canvas { context, size in
            let left: CGFloat = 28, right: CGFloat = 8, top: CGFloat = 9, bottom: CGFloat = 24
            let height = max(1, size.height - top - bottom)
            let width = max(1, size.width - left - right)
            let pitch = width / 20
            let barWidth = max(1, pitch - 3)
            let segmentHeight = height / 18
            for db in [0.0, -30, -60, -90] {
                let y = top + height * CGFloat(-db / -floorDB)
                var line = Path()
                line.move(to: CGPoint(x: left, y: y))
                line.addLine(to: CGPoint(x: size.width - right, y: y))
                context.stroke(line, with: .color(.white.opacity(0.06)), lineWidth: 0.5)
                context.draw(Text("\(Int(db))").font(.system(size: 8, design: .monospaced)).foregroundColor(.secondary),
                             at: CGPoint(x: left - 5, y: y), anchor: .trailing)
            }
            for index in 0..<20 {
                let band = snapshot.bands.indices.contains(index) ? snapshot.bands[index] : nil
                let supported = band?.supported ?? true
                let level = snapshot.available && supported ? min(0, max(floorDB, Double(band?.dbfs ?? -90))) : floorDB
                let litSegments = Int(((level - floorDB) / -floorDB * 18).rounded(.up))
                let x = left + CGFloat(index) * pitch
                for segment in 0..<18 {
                    let y = top + height - CGFloat(segment + 1) * segmentHeight
                    let rect = CGRect(x: x, y: y, width: barWidth, height: max(1, segmentHeight - 1.5))
                    let color: Color = segment >= 17 ? .red : segment >= 15 ? .orange : blue
                    context.fill(Path(roundedRect: rect, cornerRadius: 0.5),
                                 with: .color(segment < litSegments ? color : color.opacity(supported ? 0.09 : 0.025)))
                }
                if [0, 4, 8, 12, 16, 19].contains(index) {
                    let low = band.map { Double($0.lowHz) } ?? 20 * pow(1000, Double(index) / 20)
                    let high = band.map { Double($0.highHz) } ?? 20 * pow(1000, Double(index + 1) / 20)
                    let label = frequencyLabel(sqrt(low * high))
                    context.draw(Text(label).font(.system(size: 8, design: .monospaced)).foregroundColor(.secondary),
                                 at: CGPoint(x: x + barWidth / 2, y: size.height - 10))
                }
            }
        }
    }

    private func frequencyLabel(_ hz: Double) -> String {
        hz >= 1000 ? String(format: hz >= 10000 ? "%.0fk" : "%.1fk", hz / 1000) : String(format: "%.0f", hz)
    }

    private var waveformClipped: Bool {
        snapshot.available && (snapshot.waveformLeft + snapshot.waveformRight).contains {
            Double(max(abs($0.min), abs($0.max))) * waveformZoom > 1
        }
    }

    private var spectrumSummary: String {
        guard snapshot.available else { return "Waiting for generated audio" }
        guard let strongest = snapshot.bands.filter({ $0.supported }).max(by: { $0.dbfs < $1.dbfs }),
              strongest.dbfs > -90 else { return "Below minus90 dBFS. \(state)." }
        return "Strongest band \(frequencyLabel(sqrt(Double(strongest.lowHz * strongest.highHz)))) Hz, \(Int(strongest.dbfs.rounded())) dBFS. \(state)."
    }
}
