import SwiftUI

struct ConsoleMIDILearnView: View {
    @ObservedObject var model: ConsoleModel
    @Binding var target: LearnTarget

    var body: some View {
        ConsoleCard("MIDI Learn") {
            let map = model.controllerMap
            switch model.learnStage {
            case .idle:
                Picker("Control", selection: $target) {
                    ForEach(LearnTarget.allCases, id: \.self) { Text($0.rawValue).tag($0) }
                }.fixedSize()
                Text("Channel \(map.channel) · \(target.rawValue) uses CC \(map[keyPath: target.key])")
                    .foregroundStyle(.secondary)
                Text(model.canArmLearn
                     ? "Arm Learn, then move one knob on the selected MIDI input."
                     : "Start playback with a MIDI input to learn a control.")
                HStack {
                    Button("Arm Learn") { model.armLearn(target) }.disabled(!model.canArmLearn)
                    if model.learnUndo != nil {
                        Button("Undo assignment") { model.undoLearn() }.disabled(!model.canUndoLearn)
                    }
                }
            case .capture(let capture):
                Text("\(capture.target.rawValue) · Channel \(map.channel)")
                Text(capture.cursor == nil ? "Preparing MIDI input…" : "Move a knob on channel \(map.channel).")
                Button("Cancel") { model.cancelLearn() }
            case .review(let draft, _):
                Text("\(draft.target.rawValue) · CC \(draft.previous) → CC \(draft.cc)").font(.headline)
                if let other = draft.conflict {
                    Text("CC \(draft.cc) controls \(other.rawValue). Swapping moves \(other.rawValue) to CC \(draft.previous).")
                }
                if model.active { Text("Stop playback to apply this assignment.").foregroundStyle(.secondary) }
                HStack {
                    Button(draft.conflict == nil ? "Replace assignment" : "Swap assignments") { model.applyLearn() }
                        .disabled(!model.canApplyLearn)
                    Button("Cancel") { model.cancelLearn() }
                }
            }
            if !model.learnMessage.isEmpty { Text(model.learnMessage).foregroundStyle(.secondary) }
        }
    }
}
