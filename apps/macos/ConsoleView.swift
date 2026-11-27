import SwiftUI

struct ConsoleView: View {
    @ObservedObject var model: ConsoleModel
    private let consoleBuild = BuildIdentity.consoleBundle()

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 22) {
                ConsoleHeaderView(model: model, consoleBuild: consoleBuild)
                HStack(alignment: .top, spacing: 18) {
                    VStack(spacing: 18) {
                        ConsoleConnectionsView(model: model)
                        ConsoleMappingView(model: model)
                    }.frame(width: 306)
                    VStack(spacing: 18) {
                        ConsoleSessionView(model: model)
                        ConsoleInstrumentView(model: model)
                        ConsoleSignalView(model: model)
                        ConsoleCaptureView(model: model, consoleBuild: consoleBuild)
                    }
                }
                ConsoleDiagnosticsView(model: model)
                HStack {
                    Text("MAXIMUM AUDIO MADNESS").tracking(2)
                    Spacer()
                    Text("Native C++20 engine · SwiftUI console")
                }
                .font(.system(size: 10, design: .monospaced)).foregroundStyle(.secondary)
            }
            .padding(28)
        }
        .background(ConsoleStyle.background)
        .preferredColorScheme(.dark)
        .frame(minWidth: 930, minHeight: 760)
        // The session host owns polling; section views never start their own loops.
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
