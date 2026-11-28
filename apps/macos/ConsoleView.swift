import SwiftUI

enum ConsoleWorkspace: String, CaseIterable {
    case play = "Play", sound = "Sound", midi = "MIDI"
}

enum MidiWorkspacePage: String, CaseIterable {
    case monitor = "Monitor", learn = "Learn", connections = "Connections"
}

@MainActor
final class ConsoleNavigation: ObservableObject {
    @Published var workspace = ConsoleWorkspace.play
    @Published var inspecting = false
    @Published var parameterID = 0
    @Published var midiPage = MidiWorkspacePage.monitor
    @Published var learnTarget = LearnTarget.cutoff
    @Published var keyboardRange = 4
    @Published var ccBank = 4
    @Published var ccHalf = 0

    func show(_ workspace: ConsoleWorkspace) {
        self.workspace = workspace
        inspecting = false
    }
}

struct ConsoleView: View {
    @ObservedObject var model: ConsoleModel
    @ObservedObject var navigation: ConsoleNavigation
    private let consoleBuild = BuildIdentity.consoleBundle()

    var body: some View {
        ConsoleWorkspaceFrame(model: model, consoleBuild: consoleBuild,
                              navigation: navigation)
            // This host survives tab changes, inspector presentation and resizes.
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
}

struct ConsoleWorkspaceFrame: View {
    @ObservedObject var model: ConsoleModel
    let consoleBuild: BuildIdentity
    @ObservedObject var navigation: ConsoleNavigation

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            HStack(spacing: 16) {
                Text("MAM").font(.system(size: 24, weight: .black, design: .rounded))
                Picker("Workspace", selection: Binding(get: { navigation.workspace }, set: navigation.show)) {
                    ForEach(ConsoleWorkspace.allCases, id: \.self) { Text($0.rawValue).tag($0) }
                }
                .labelsHidden().pickerStyle(.segmented).frame(maxWidth: 280)
                Spacer()
                Toggle(isOn: $navigation.inspecting) { Label("Inspector", systemImage: "sidebar.right") }
                    .toggleStyle(.button)
            }
            ConsoleSessionView(model: model) {
                navigation.midiPage = .connections
                navigation.show(.midi)
            }
            GeometryReader { area in
                let sideBySide = area.size.width >= 1150
                HStack(alignment: .top, spacing: 12) {
                    if !navigation.inspecting || sideBySide {
                        ScrollView {
                            workspaceContent(compact: area.size.width - (navigation.inspecting && sideBySide ? 378 : 0) < 780)
                                .frame(maxWidth: .infinity, alignment: .topLeading)
                        }
                        .frame(maxWidth: .infinity)
                    }
                    if navigation.inspecting {
                        ScrollView {
                            ConsoleInspectorView(model: model, consoleBuild: consoleBuild, parameterID: $navigation.parameterID)
                        }
                        .frame(maxWidth: sideBySide ? 366 : .infinity)
                    }
                }
            }
            ConsoleSignalView(model: model)
            HStack(spacing: 18) {
                Text("Console  " + consoleBuild.label)
                Text("Core  " + (model.coreBuild?.label ?? "Loading…"))
            }
            .font(.caption.monospaced()).foregroundStyle(.secondary).textSelection(.enabled)
        }
        .padding(16)
        .background(ConsoleStyle.background)
        .preferredColorScheme(.dark)
        .frame(minWidth: 740, minHeight: 660)
    }

    @ViewBuilder private func workspaceContent(compact: Bool) -> some View {
        switch navigation.workspace {
        case .play: ConsoleInstrumentView(model: model, navigation: navigation, performance: true)
        case .sound: ConsoleInstrumentView(model: model, navigation: navigation, performance: false)
        case .midi:
            VStack(alignment: .leading, spacing: 10) {
                Picker("MIDI view", selection: $navigation.midiPage) {
                    ForEach(MidiWorkspacePage.allCases, id: \.self) { Text($0.rawValue).tag($0) }
                }.pickerStyle(.segmented).labelsHidden().fixedSize()
                switch navigation.midiPage {
                case .monitor:
                    ConsoleControllerView(model: model, navigation: navigation, compact: compact)
                case .learn:
                    ConsoleMIDILearnView(model: model, target: $navigation.learnTarget)
                case .connections:
                    HStack(alignment: .top, spacing: 12) {
                        ConsoleConnectionsView(model: model)
                        ConsoleMappingView(model: model)
                    }
                }
            }
        }
    }
}
