import SwiftUI

// These controls navigate the display. They have no MIDI or parameter send path.
private enum ControllerMonitorLayout {
    static let viewportStarts = [0, 12, 24, 36, 48, 60, 72, 84, 96, 103]
    static let columns = 8
    static let bankSize = 2 * columns

    static func bankLabel(_ bank: Int) -> String {
        "CC \(bank * bankSize)–\((bank + 1) * bankSize - 1)"
    }
}

struct ConsoleObservedKeyboard: View {
    @ObservedObject var model: ConsoleModel
    @Binding var rangeIndex: Int

    var body: some View {
        let first = ControllerMonitorLayout.viewportStarts[rangeIndex]
        let readings = model.liveController
        let keys = readings?.keys ?? []
        let running = model.snapshot.state == .running && !model.pendingStart && !model.terminating
        let voice = model.snapshot.renderer
        let rangeLabel = midiPitchName(first) + " – " + midiPitchName(first + 24)
        VStack(alignment: .leading, spacing: 6) {
            HStack(spacing: 10) {
                Text("Keyboard input").font(.headline)
                Text(readings != nil ? "Ch \(model.controllerMap.channel)" : model.snapshot.state == .running ? "Awaiting readings" : model.snapshot.state.rawValue.capitalized)
                    .font(.caption).foregroundStyle(.secondary)
                Spacer()
                Button { rangeIndex -= 1 } label: { Image(systemName: "chevron.left") }
                    .disabled(rangeIndex == 0).accessibilityLabel("Show lower notes")
                Text(rangeLabel).font(.caption.monospaced()).frame(minWidth: 66)
                Button { rangeIndex += 1 } label: { Image(systemName: "chevron.right") }
                    .disabled(rangeIndex == ControllerMonitorLayout.viewportStarts.count - 1).accessibilityLabel("Show higher notes")
            }
            piano(first: first, keys: keys)
                .frame(height: 62)
                .accessibilityElement(children: .ignore)
                .accessibilityLabel("Observed keyboard, " + rangeLabel)
                .accessibilityValue(keySummary(keys))
                .help("H marks a held key and S marks a pedal-sustained key. Arrows move the display range.")
            ViewThatFits(in: .horizontal) {
                HStack(spacing: 16) { keyValues(keys); voiceValues(readings) }
                VStack(alignment: .leading, spacing: 3) { keyValues(keys); voiceValues(readings) }
            }
            .font(.caption.monospacedDigit())
            HStack(spacing: 14) {
                Text("Active note  " + (running ? midiPitchName(voice.activeNote) : "—"))
                Text("Voices  " + (running ? "\(voice.activeVoices) / \(model.selectedInstrument?.voices ?? 1)" : "—"))
                Text("Pedal  " + (running ? (voice.sustain ? "Down" : "Up") : "—"))
            }.font(.caption).foregroundStyle(.secondary)
        }
    }

    private func keyValues(_ keys: [ControllerReadings.Key]) -> some View {
        Text("Keys  " + keySummary(keys)).fixedSize(horizontal: false, vertical: true)
    }

    private func keySummary(_ keys: [ControllerReadings.Key]) -> String {
        guard !keys.isEmpty else { return "—" }
        return keys.map { "\(midiPitchName($0.note)) \($0.sustained ? "sustained" : "held") \($0.velocity)" }.joined(separator: " · ")
    }

    private func voiceValues(_ readings: ControllerReadings?) -> some View {
        let names = (readings?.voices ?? []).map { midiPitchName($0.note) + ($0.releasing ? " release" : "") }
        return Text("Voice pitches  " + (names.isEmpty ? "—" : names.joined(separator: " · ")))
            .fixedSize(horizontal: false, vertical: true)
    }

    private func piano(first: Int, keys: [ControllerReadings.Key]) -> some View {
        Canvas { context, size in
            let notes = first...(first + 24)
            let blackClasses = [1, 3, 6, 8, 10]
            let whites = notes.filter { !blackClasses.contains($0 % 12) }
            let width = size.width / CGFloat(whites.count)
            func draw(_ pitch: Int, x: CGFloat, black: Bool) {
                let key = keys.first { $0.note == pitch }
                let w = black ? width * 0.60 : width
                let h = black ? size.height * 0.61 : size.height
                let rect = CGRect(x: x + 1, y: 0, width: w - 2, height: h)
                let fill = key.map { $0.sustained ? ConsoleStyle.pink : ConsoleStyle.blue }
                context.fill(Path(roundedRect: rect, cornerRadius: 3),
                             with: .color(fill ?? (black ? Color(white: 0.12) : Color(white: 0.80))))
                let label = key.map { $0.sustained ? "S" : "H" } ?? (pitch % 12 == 0 ? midiPitchName(pitch) : "")
                if !label.isEmpty {
                    context.draw(Text(label).font(.caption.bold()).foregroundColor(.black),
                                 at: CGPoint(x: rect.midX, y: h - 4), anchor: .bottom)
                }
            }
            for (i, pitch) in whites.enumerated() { draw(pitch, x: CGFloat(i) * width, black: false) }
            for (i, pitch) in whites.enumerated() where notes.contains(pitch + 1) && blackClasses.contains((pitch + 1) % 12) {
                draw(pitch + 1, x: (CGFloat(i + 1) - 0.30) * width, black: true)
            }
        }
    }
}

struct ConsoleControllerView: View {
    @ObservedObject var model: ConsoleModel
    @ObservedObject var navigation: ConsoleNavigation
    let compact: Bool

    var body: some View {
        let readings = model.liveController
        let group = navigation.ccBank * ControllerMonitorLayout.bankSize
        let count = compact ? ControllerMonitorLayout.columns : ControllerMonitorLayout.bankSize
        let start = group + (compact ? navigation.ccHalf * count : 0)
        VStack(alignment: .leading, spacing: 10) {
            VStack(alignment: .leading, spacing: 9) {
                HStack {
                    Text("Control changes").font(.headline)
                    Spacer()
                    Picker("CC bank", selection: $navigation.ccBank) {
                        ForEach(0..<(128 / ControllerMonitorLayout.bankSize), id: \.self) { bank in
                            Text(ControllerMonitorLayout.bankLabel(bank)).tag(bank)
                        }
                    }.fixedSize()
                    if compact {
                        Picker("Bank half", selection: $navigation.ccHalf) {
                            Text("\(group)–\(group + count - 1)").tag(0)
                            Text("\(group + count)–\(group + 2 * count - 1)").tag(1)
                        }.pickerStyle(.segmented).labelsHidden().fixedSize()
                    }
                }
                LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 4), count: ControllerMonitorLayout.columns), spacing: 6) {
                    ForEach(start..<(start + count), id: \.self) { cc in
                        ObservedDial(cc: cc, value: readings?.cc[cc])
                    }
                }
                HStack(spacing: 20) {
                    Text("Pitch bend  " + (readings?.bend.map { String($0 - 8192) } ?? "—"))
                    Text("Modulation · CC1  " + (readings?.cc[1].map(String.init) ?? "—"))
                }.font(.caption.monospacedDigit())
                .help("A dash means no value has been received on the selected channel.")
                Divider()
                ConsoleObservedKeyboard(model: model, rangeIndex: $navigation.keyboardRange)
            }
            .padding(14).frame(maxWidth: .infinity, alignment: .leading)
            .background(ConsoleStyle.panel, in: RoundedRectangle(cornerRadius: 8))
            .overlay(RoundedRectangle(cornerRadius: 8).stroke(.white.opacity(0.07), lineWidth: 1))
            ConsoleCard("Recent MIDI input") {
                if let readings, !readings.events.isEmpty {
                    ForEach(Array(readings.events.indices.reversed()), id: \.self) { i in
                        HStack {
                            Text(readings.events[i].summary)
                            Spacer()
                            Text("#\(readings.evicted + UInt64(i) + 1)")
                        }.font(.caption.monospaced())
                    }
                    if readings.evicted > 0 {
                        Text("\(readings.evicted) older display events evicted").font(.caption).foregroundStyle(.secondary)
                    }
                } else {
                    Text("Waiting for input on the selected channel.").font(.caption).foregroundStyle(.secondary)
                }
            }
        }
    }
}

private struct ObservedDial: View {
    let cc: Int
    let value: Int?

    var body: some View {
        VStack(spacing: 2) {
            ZStack {
                Circle().trim(from: 0, to: 0.75).stroke(.secondary.opacity(0.4), lineWidth: 3)
                    .rotationEffect(.degrees(135))
                if let value {
                    Circle().trim(from: 0, to: 0.75 * CGFloat(value) / 127)
                        .stroke(ConsoleStyle.blue, style: StrokeStyle(lineWidth: 3, lineCap: .round))
                        .rotationEffect(.degrees(135))
                }
                Text(value.map(String.init) ?? "—").font(.caption.monospacedDigit())
            }.frame(width: 36, height: 36)
            Text("CC \(cc)").font(.caption.monospaced()).foregroundStyle(.secondary)
        }
        .accessibilityElement(children: .ignore)
        .help(value.map { "CC \(cc) received \($0)" } ?? "No value received for CC \(cc)")
        .accessibilityLabel("Control change \(cc)")
        .accessibilityValue(value.map(String.init) ?? "Unobserved")
    }
}
