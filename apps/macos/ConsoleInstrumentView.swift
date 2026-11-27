import SwiftUI

struct ConsoleInstrumentView: View {
    @ObservedObject var model: ConsoleModel

    let performance: Bool

    private var controlParameters: [ParameterDescriptor] {
        model.visibleParameters.filter { parameter in
            if performance { return (0...2).contains(parameter.id) }
            return parameter.choices.isEmpty && parameter.id != 3 && !(5...8).contains(parameter.id)
        }
    }

    var body: some View {
        ConsoleCard(performance ? "Performance controls" : "Sound editor") {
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
                if performance { ConsoleNoteReadout(model: model) }
                if !performance, let waveform = model.visibleParameters.first(where: { !$0.choices.isEmpty }) {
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
                LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 24), count: performance ? 3 : 2), spacing: 14) {
                    ForEach(controlParameters) { parameter in
                        ConsoleParameterControl(model: model, parameter: parameter)
                    }
                }
                if !performance && model.instrument == .poly {
                    Divider()
                    Text("AMPLITUDE / FILTER ENVELOPE").font(.system(size: 10, weight: .medium, design: .monospaced)).foregroundStyle(.secondary)
                    LazyVGrid(columns: [GridItem(.flexible(), spacing: 24), GridItem(.flexible(), spacing: 24)], spacing: 14) {
                        ForEach(model.visibleParameters.filter { (5...8).contains($0.id) }) { parameter in
                            ConsoleParameterControl(model: model, parameter: parameter)
                        }
                    }
                }
                if model.parameters.isEmpty { Text("Loading instrument definitions…").font(.caption).foregroundStyle(.secondary) }
                if !performance {
                    Divider()
                    HStack {
                        Button("Load preset…", action: { ConsoleFileActions.loadPreset(for: model) }).disabled(model.active || model.parameters.isEmpty || model.presetBusy)
                        Button("Save preset…", action: { ConsoleFileActions.savePreset(for: model) }).disabled(model.parameters.isEmpty || !model.validControlMap || model.presetBusy || model.pendingStart || model.terminating)
                        Spacer()
                        if model.presetBusy { ProgressView().controlSize(.small) }
                    }
                }
            }
        }
    }
}

struct ConsoleParameterControl: View {
    @ObservedObject var model: ConsoleModel
    let parameter: ParameterDescriptor

    var body: some View {
        VStack(alignment: .leading, spacing: 5) {
            HStack {
                Text(parameter.name).font(.system(size: 12, weight: .medium))
                Spacer()
                Text(parameter.formatted(model.values[parameter.id] ?? parameter.defaultValue))
                    .font(.system(size: 11, design: .monospaced)).foregroundStyle(ConsoleStyle.blue)
            }
            Slider(value: Binding(
                get: { min(1, max(0, parameter.normalized(model.values[parameter.id] ?? parameter.defaultValue))) },
                set: { model.setParameter(parameter, normalized: $0) }
            ), in: 0...1, onEditingChanged: { model.setEditing(parameter.id, active: $0) })
            .tint(parameter.id == 3 ? ConsoleStyle.pink : ConsoleStyle.blue)
            .accessibilityLabel(parameter.name)
            .accessibilityValue(parameter.formatted(model.values[parameter.id] ?? parameter.defaultValue))
            .disabled(!model.canEditSound)
            .onDisappear { model.setEditing(parameter.id, active: false) }
        }
    }
}

private struct ConsoleNoteReadout: View {
    @ObservedObject var model: ConsoleModel

    private var noteName: String {
        let note = model.snapshot.renderer.activeNote
        guard model.snapshot.state == .running, (0...127).contains(note) else { return "—" }
        let names = ["C", "C♯", "D", "D♯", "E", "F", "F♯", "G", "G♯", "A", "A♯", "B"]
        return names[note % 12] + String(note / 12 - 1)
    }

    var body: some View {
        let running = model.snapshot.state == .running
        let voice = model.snapshot.renderer
        HStack(spacing: 24) {
            reading("Active note", noteName)
            reading("Sounding voices", String(running ? voice.activeVoices : 0) + " / " + String(model.selectedInstrument?.voices ?? 1))
            reading("Sustain", running && voice.sustain ? "On" : "Off")
        }
        .padding(16)
        .background(ConsoleStyle.background, in: RoundedRectangle(cornerRadius: 6))
    }

    private func reading(_ label: String, _ value: String) -> some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(label).font(.caption).foregroundStyle(.secondary)
            Text(value).font(.title.monospacedDigit()).foregroundStyle(ConsoleStyle.blue)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .accessibilityElement(children: .combine)
    }
}
