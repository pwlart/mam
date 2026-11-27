import AppKit
import SwiftUI
import UniformTypeIdentifiers

private enum Studio {
    static let background = Color(red: 0.065, green: 0.073, blue: 0.09)
    static let panel = Color(red: 0.09, green: 0.10, blue: 0.12)
    static let pink = Color(red: 0.93, green: 0.22, blue: 0.65)
    static let blue = Color(red: 0.18, green: 0.70, blue: 0.96)
}

struct ConsoleView: View {
    @ObservedObject var model: ConsoleModel
    private let consoleBuild = BuildIdentity.consoleBundle()

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 22) {
                header
                HStack(alignment: .top, spacing: 18) {
                    VStack(spacing: 18) { devices; routing }.frame(width: 306)
                    VStack(spacing: 18) { transport; instrument; output; capture }
                }
                diagnostics
                HStack {
                    Text("MAXIMUM AUDIO MADNESS").tracking(2)
                    Spacer()
                    Text("Native C++20 engine · SwiftUI console")
                }
                .font(.system(size: 10, design: .monospaced)).foregroundStyle(.secondary)
            }
            .padding(28)
        }
        .background(Studio.background)
        .preferredColorScheme(.dark)
        .frame(minWidth: 930, minHeight: 760)
        .task {
            model.load()
            while !Task.isCancelled {
                model.poll()
                model.pollVisualization()
                do { try await Task.sleep(for: .milliseconds(33)) }
                catch { break }
            }
        }
    }

    private var header: some View {
        HStack(alignment: .center) {
            VStack(alignment: .leading, spacing: 4) {
                Text("MAM").font(.system(size: 42, weight: .black, design: .rounded)).tracking(-2)
                Text("PLAY / SHAPE / EXPLORE")
                    .font(.system(size: 11, weight: .medium, design: .monospaced)).tracking(2).foregroundStyle(Studio.blue)
            }
            Spacer()
            VStack(alignment: .trailing, spacing: 7) {
                Text("LIVE CONSOLE").font(.system(size: 11, weight: .semibold, design: .monospaced)).tracking(1.5)
                Text("Acid + Poly · Community preview").font(.caption).foregroundStyle(.secondary)
                Text("Console  " + consoleBuild.label)
                    .font(.system(size: 10, design: .monospaced)).textSelection(.enabled)
                    .help(consoleBuild.gitRevision)
                Text("Core     " + (model.coreBuild?.label ?? "Loading identity…"))
                    .font(.system(size: 10, design: .monospaced)).textSelection(.enabled)
                    .help(model.coreBuild?.gitRevision ?? "Core identity unavailable")
            }
        }
    }

    private var devices: some View {
        card("01", "Connections") {
            VStack(alignment: .leading, spacing: 18) {
                VStack(alignment: .leading, spacing: 6) {
                    Text("Audio output").font(.caption).foregroundStyle(.secondary)
                    Picker("Audio output", selection: Binding(get: { model.selection.audioUID ?? "" }, set: model.selectAudio)) {
                        Text("Choose an output…").tag("")
                        if let uid = model.selection.audioUID, model.inventory?.output(for: uid) == nil {
                            Text(model.refreshing ? "Refreshing output…" : model.inventory?.audio.available == false ? "Audio service unavailable" : "Saved output unavailable").tag(uid)
                        }
                        ForEach(Array((model.inventory?.outputs ?? []).enumerated()), id: \.offset) { _, output in
                            Text(output.name).tag(output.uid)
                        }
                    }.labelsHidden().disabled(model.active || model.refreshing)
                }
                VStack(alignment: .leading, spacing: 6) {
                    Text("MIDI input").font(.caption).foregroundStyle(.secondary)
                    Picker("MIDI input", selection: Binding(get: { model.selection.midiID ?? 0 }, set: model.selectMIDI)) {
                        Text("Choose an input…").tag(Int32(0))
                        if let id = model.selection.midiID, model.inventory?.input(for: id) == nil {
                            Text(model.refreshing ? "Refreshing input…" : model.inventory?.midi.available == false ? "MIDI service unavailable" : "Saved input unavailable").tag(id)
                        }
                        ForEach(Array((model.inventory?.inputs ?? []).enumerated()), id: \.offset) { _, input in
                            Text(input.displayName).tag(input.uniqueID)
                        }
                    }.labelsHidden().disabled(model.active || model.refreshing)
                    if let id = model.selection.midiID {
                        Text(verbatim: "Source ID: " + String(id))
                            .font(.system(size: 10, design: .monospaced)).foregroundStyle(.secondary)
                            .textSelection(.enabled)
                    }
                }
                HStack {
                    Button(action: model.refresh) { Label("Refresh", systemImage: "arrow.clockwise") }
                        .disabled(model.active || model.refreshing)
                    if model.refreshing { ProgressView().controlSize(.small) }
                    Spacer()
                }
                Text("Select your interface and keyboard input. Start with the interface volume low. Playback starts only when you press Start.")
                    .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                if !model.connectionGuidance.isEmpty {
                    Label {
                        Text(model.connectionGuidance).fixedSize(horizontal: false, vertical: true)
                    } icon: { Image(systemName: "cable.connector") }
                    .font(.caption).foregroundStyle(Studio.blue)
                }
            }
        }
    }

    private var routing: some View {
        card("02", "Controller mapping") {
            VStack(alignment: .leading, spacing: 12) {
                Stepper("MIDI channel  \(model.channel)", value: $model.channel, in: 1...16)
                Divider()
                Stepper("Cutoff  CC \(model.cutoffCC)", value: $model.cutoffCC, in: 0...119)
                Stepper("Resonance  CC \(model.resonanceCC)", value: $model.resonanceCC, in: 0...119)
                Stepper("Envelope  CC \(model.envelopeCC)", value: $model.envelopeCC, in: 0...119)
                if !model.validControlMap {
                    Text("Choose distinct CC numbers. CC64 is reserved for sustain.").foregroundStyle(.orange).font(.caption)
                } else {
                    Text("Sustain CC64 · Pitch ±2 semitones\nMappings apply to the next session.")
                        .font(.caption).foregroundStyle(.secondary)
                }
            }
            .font(.system(size: 12, design: .monospaced))
            .disabled(model.active)
        }
    }

    private var transport: some View {
        card("03", "Session") {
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
                        .buttonStyle(.borderedProminent).tint(model.canStart ? Studio.pink : Color.gray)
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

    private var instrument: some View {
        card("04", "Instrument") {
            VStack(alignment: .leading, spacing: 14) {
                HStack(spacing: 12) {
                    Picker("Instrument", selection: Binding(get: { model.instrument }, set: model.selectInstrument)) {
                        ForEach(model.instruments) { instrument in
                            Text("\(instrument.name) · \(instrument.voices) \(instrument.voices == 1 ? "voice" : "voices")").tag(instrument.id)
                        }
                    }
                    .labelsHidden().pickerStyle(.segmented).disabled(model.active || model.parameters.isEmpty)
                    .help("Switch instruments while stopped. Selecting an instrument loads its default sound.")
                    Menu("Sounds") {
                        ForEach(FactorySound.allCases) { sound in
                            Button(sound.rawValue) { model.applyFactorySound(sound) }
                        }
                    }.disabled(model.active || model.parameters.isEmpty)
                }
                Text(model.instrument == .acid ? "Monophonic bass and leads. Instrument and sound choices apply while stopped." : "Eight independent voices for chords and sustained textures. Instrument and sound choices apply while stopped.")
                    .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                if let waveform = model.visibleParameters.first(where: { !$0.choices.isEmpty }) {
                    HStack {
                        Text(waveform.name).font(.system(size: 12, weight: .medium))
                        Spacer()
                        Picker(waveform.name, selection: Binding(
                            get: { model.values[waveform.id] ?? waveform.defaultValue },
                            set: { model.setParameter(waveform, value: $0) }
                        )) {
                            ForEach(waveform.choices(for: model.instrument)) { choice in Text(choice.name).tag(choice.value) }
                        }.labelsHidden().frame(width: 180).disabled(!model.canEditSound)
                    }
                }
                LazyVGrid(columns: [GridItem(.flexible(), spacing: 24), GridItem(.flexible(), spacing: 24)], spacing: 14) {
                    ForEach(model.visibleParameters.filter { $0.choices.isEmpty && !(5...8).contains($0.id) && $0.id != 3 }) { parameter in
                        parameterControl(parameter)
                    }
                }
                if model.instrument == .poly {
                    Divider()
                    Text("AMPLITUDE / FILTER ENVELOPE").font(.system(size: 10, weight: .medium, design: .monospaced)).foregroundStyle(.secondary)
                    LazyVGrid(columns: [GridItem(.flexible(), spacing: 24), GridItem(.flexible(), spacing: 24)], spacing: 14) {
                        ForEach(model.visibleParameters.filter { (5...8).contains($0.id) }) { parameter in
                            parameterControl(parameter)
                        }
                    }
                }
                if let output = model.visibleParameters.first(where: { $0.id == 3 }) { parameterControl(output) }
                if model.parameters.isEmpty { Text("Loading instrument definitions…").font(.caption).foregroundStyle(.secondary) }
                Divider()
                HStack {
                    Button("Load preset…", action: loadPreset).disabled(model.active || model.parameters.isEmpty || model.presetBusy)
                    Button("Save preset…", action: savePreset).disabled(model.parameters.isEmpty || !model.validControlMap || model.presetBusy || model.pendingStart || model.terminating)
                    Spacer()
                    if model.presetBusy { ProgressView().controlSize(.small) }
                    Text("Native synth / no samples").font(.system(size: 10, design: .monospaced)).foregroundStyle(.secondary)
                }
            }
        }
    }

    private func parameterControl(_ parameter: ParameterDescriptor) -> some View {
        VStack(alignment: .leading, spacing: 5) {
            HStack {
                Text(parameter.name).font(.system(size: 12, weight: .medium))
                Spacer()
                Text(parameter.formatted(model.values[parameter.id] ?? parameter.defaultValue))
                    .font(.system(size: 11, design: .monospaced)).foregroundStyle(Studio.blue)
            }
            Slider(value: Binding(
                get: { min(1, max(0, parameter.normalized(model.values[parameter.id] ?? parameter.defaultValue))) },
                set: { model.setParameter(parameter, normalized: $0) }
            ), in: 0...1, onEditingChanged: { model.setEditing(parameter.id, active: $0) })
            .tint(parameter.id == 3 ? Studio.pink : Studio.blue)
            .accessibilityLabel(parameter.name)
            .accessibilityValue(parameter.formatted(model.values[parameter.id] ?? parameter.defaultValue))
            .disabled(!model.canEditSound)
        }
    }

    private var output: some View {
        card("05", "Signal") {
            HStack(alignment: .center, spacing: 24) {
                VStack(alignment: .leading, spacing: 6) {
                    Text(noteName(model.snapshot.renderer.activeNote)).font(.system(size: 32, weight: .medium, design: .monospaced)).foregroundStyle(Studio.blue)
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
                message: model.visualizationMessage, toggleHold: model.toggleVisualizationHold)
        }
    }

    private var capture: some View {
        card("06", "Audio history") {
            HStack {
                VStack(alignment: .leading, spacing: 5) {
                    Text(String(format: "%.1f s available · Float32 stereo", model.snapshot.capture.seconds))
                        .font(.system(size: 12, design: .monospaced))
                    Text("Rolling last 10 seconds of MAM output. Retained after Stop; a new Start clears it.")
                        .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                }
                Spacer()
                Button("Export WAV + debug…", action: exportCapture).disabled(!model.canExportCapture)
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
                                .foregroundStyle(model.pendingControlTargets[parameter.id] == nil ? Studio.blue : .orange)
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

    private func exportCapture() {
        model.prepareCapture { result in
            guard case .success(let prepared) = result else { return }
            let panel = NSSavePanel()
            panel.title = "Export recent MAM output and debug metadata"
            panel.allowedContentTypes = [.wav]
            let stamp = DateFormatter()
            stamp.dateFormat = "yyyyMMdd-HHmmss"
            panel.nameFieldStringValue = "mam-capture-" + stamp.string(from: Date()) + ".wav"
            panel.message = "Audio is already frozen. Saves a Float32 WAV and matching JSON report. Choose a new filename; existing files are preserved."
            guard panel.runModal() == .OK, let url = panel.url else {
                model.cancelPreparedCapture()
                return
            }
            model.savePreparedCapture(prepared, to: url)
        }
    }

    private var diagnostics: some View {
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

    private var stateColor: Color {
        switch model.snapshot.state {
        case .running: .green
        case .failed: .orange
        case .preparing, .stopping: Studio.blue
        default: .secondary
        }
    }

    private func card<Content: View>(_ number: String, _ title: String, @ViewBuilder content: () -> Content) -> some View {
        VStack(alignment: .leading, spacing: 17) {
            HStack(spacing: 10) {
                Text(number).foregroundStyle(Studio.pink).font(.system(size: 10, design: .monospaced))
                Text(title).font(.system(size: 13, weight: .semibold))
                Spacer()
            }
            content()
        }
        .padding(18).frame(maxWidth: .infinity, alignment: .leading)
        .background(Studio.panel, in: RoundedRectangle(cornerRadius: 8))
        .overlay(RoundedRectangle(cornerRadius: 8).stroke(.white.opacity(0.07), lineWidth: 1))
    }

    private func metric(_ label: String, _ value: UInt64) -> some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(label).font(.system(size: 9)).foregroundStyle(.secondary)
            Text(value.formatted()).font(.system(size: 12, design: .monospaced))
        }
    }

    private func noteName(_ note: Int) -> String {
        guard (0...127).contains(note) else { return "—" }
        return ["C", "C♯", "D", "D♯", "E", "F", "F♯", "G", "G♯", "A", "A♯", "B"][note % 12] + String(note / 12 - 1)
    }

    private func savePreset() {
        let panel = NSSavePanel()
        panel.title = "Save MAM sound preset"
        panel.allowedContentTypes = [.json]
        panel.nameFieldStringValue = "\(model.instrument == .acid ? "acid" : "poly").mam-preset.json"
        guard panel.runModal() == .OK, let url = panel.url else { return }
        let preset = model.makePreset()
        model.presetBusy = true
        Task {
            do {
                try await Task.detached(priority: .utility) {
                    let encoder = JSONEncoder()
                    encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
                    try encoder.encode(preset).write(to: url, options: .atomic)
                }.value
            } catch { model.report("Preset could not be saved: \(error.localizedDescription)") }
            model.presetBusy = false
        }
    }

    private func loadPreset() {
        let panel = NSOpenPanel()
        panel.title = "Load MAM sound preset"
        panel.allowedContentTypes = [.json]
        panel.allowsMultipleSelection = false
        guard panel.runModal() == .OK, let url = panel.url else { return }
        model.presetBusy = true
        Task {
            do {
                let preset = try await Task.detached(priority: .utility) {
                    let file = try FileHandle(forReadingFrom: url)
                    defer { try? file.close() }
                    let data = try file.read(upToCount: 65_537) ?? Data()
                    guard data.count <= 65_536 else { throw ConsoleFailure(message: "Preset exceeds 64 KB.") }
                    return try JSONDecoder().decode(ConsolePreset.self, from: data)
                }.value
                model.applyPreset(preset)
            } catch { model.report("Preset could not be loaded: \(error.localizedDescription)") }
            model.presetBusy = false
        }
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
                        .fill((index >= 33 ? Color.red : index >= 28 ? Color.orange : Studio.blue).opacity(lit ? 1 : 0.12))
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
