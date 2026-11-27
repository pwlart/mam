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
        save(for: model, title: "sound preset",
             filename: "\(model.instrument == .acid ? "acid" : "poly").mam-preset.json") { model.makePreset() }
    }

    static func loadPreset(for model: ConsoleModel) {
        load(ConsolePreset.self, for: model, title: "sound preset") { preset, name in
            model.applyPreset(preset, name: name)
        }
    }

    static func saveMap(for model: ConsoleModel) {
        guard !model.active, model.controllerMap.validationError == nil else { return }
        save(for: model, title: "controller map", filename: "controller.mam-map.json") { model.controllerMap }
    }

    static func loadMap(for model: ConsoleModel) {
        load(ConsoleControllerMap.self, for: model, title: "controller map") { map, _ in
            model.applyControllerMap(map)
        }
    }

    private static func save<Document: Encodable & Sendable>(for model: ConsoleModel, title: String,
            filename: String, document: () -> Document) {
        guard model.fileOperation == .idle else { return }
        model.fileOperation = .saving
        let panel = NSSavePanel()
        panel.title = "Save MAM " + title
        panel.allowedContentTypes = [.json]
        panel.nameFieldStringValue = filename
        guard panel.runModal() == .OK, let url = panel.url else { model.fileOperation = .idle; return }
        let snapshot = document()
        Task {
            defer { model.fileOperation = .idle }
            do {
                try await Task.detached(priority: .utility) {
                    try ConsoleDocumentFile.write(snapshot, to: url)
                }.value
            } catch { model.report("Could not save the " + title + ". " + error.localizedDescription) }
        }
    }

    private static func load<Document: Decodable & Sendable>(_ type: Document.Type, for model: ConsoleModel,
            title: String, apply: @escaping @MainActor (Document, String) -> Void) {
        guard !model.active, model.fileOperation == .idle else { return }
        model.fileOperation = .loading
        let panel = NSOpenPanel()
        panel.title = "Load MAM " + title
        panel.allowedContentTypes = [.json]
        panel.allowsMultipleSelection = false
        guard panel.runModal() == .OK, let url = panel.url else { model.fileOperation = .idle; return }
        Task {
            defer { model.fileOperation = .idle }
            do {
                let document = try await Task.detached(priority: .utility) {
                    try ConsoleDocumentFile.read(type, from: url)
                }.value
                apply(document, url.deletingPathExtension().lastPathComponent)
            } catch { model.report("Could not load the " + title + ". " + error.localizedDescription) }
        }
    }
}
