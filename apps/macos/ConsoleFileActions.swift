import AppKit
import UniformTypeIdentifiers

// File panels and asynchronous persistence stay outside view construction.
// Audio capture is frozen by the model before its save panel is presented.
@MainActor
enum ConsoleFileActions {
    static func exportCapture(for model: ConsoleModel) {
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

    static func savePreset(for model: ConsoleModel) {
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

    static func loadPreset(for model: ConsoleModel) {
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
                model.applyPreset(preset, name: url.deletingPathExtension().lastPathComponent)
            } catch { model.report("Preset could not be loaded: \(error.localizedDescription)") }
            model.presetBusy = false
        }
    }
}
