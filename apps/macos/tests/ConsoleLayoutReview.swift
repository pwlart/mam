import AppKit
import SwiftUI

@main
struct ConsoleLayoutReview {
    @MainActor static func main() async throws {
        let output = URL(fileURLWithPath: CommandLine.arguments[1], isDirectory: true)
        _ = NSApplication.shared
        let (model, backend) = try await readyModel()
        let navigation = ConsoleNavigation()
        let build = BuildIdentity(version: "0.1.0", gitRevision: "layout-fixture", gitDirty: false, buildType: "Release")

        func snapshot(_ name: String, _ size: CGSize, textSize: DynamicTypeSize = .large) throws {
            let frame = ConsoleWorkspaceFrame(model: model, consoleBuild: build, navigation: navigation)
                .environment(\.dynamicTypeSize, textSize)
                .environment(\.colorScheme, .dark)
                .frame(width: size.width, height: size.height)
            let host = NSHostingView(rootView: frame)
            host.appearance = NSAppearance(named: .darkAqua)
            let window = NSWindow(contentRect: CGRect(origin: .zero, size: size),
                                  styleMask: [.borderless], backing: .buffered, defer: false)
            window.contentView = host
            host.layoutSubtreeIfNeeded()
            window.displayIfNeeded()
            guard let bitmap = host.bitmapImageRepForCachingDisplay(in: host.bounds) else {
                throw StateTestFailure(message: "Could not capture " + name)
            }
            host.cacheDisplay(in: host.bounds, to: bitmap)
            guard host.bounds.size == size, let png = bitmap.representation(using: .png, properties: [:]) else {
                throw StateTestFailure(message: "Incorrect layout bounds or image format for " + name)
            }
            try png.write(to: output.appendingPathComponent(name + ".png"), options: .withoutOverwriting)
        }

        let normal = CGSize(width: 980, height: 820)
        let narrow = CGSize(width: 740, height: 660)
        try snapshot("play-idle", normal)
        navigation.show(.midi)
        try snapshot("midi-narrow", narrow)
        navigation.midiPage = .connections
        try snapshot("controller-map-files", normal)
        navigation.midiPage = .monitor
        model.applyFactorySound(.polyPad)
        model.start()
        try backend.acknowledgeStart(true)
        try await until("fixture Start") { backend.pendingSnapshots == 1 }
        let history = CaptureStatus(frames: 48000, totalFrames: 48000, sampleRate: 48000)
        var live = EngineSnapshot()
        live.state = .running
        live.audioStarted = true
        live.sampleRateHz = 48000
        live.bufferFrames = 128
        live.renderer.instrument = .poly
        live.renderer.parameterValues = model.parameters.map { model.values[$0.id] ?? $0.defaultValue }
        live.renderer.messages = 12
        live.renderer.activeVoices = 3
        live.renderer.activeNote = 64
        live.renderer.heldKeys = 3
        live.renderer.notesStarted = 3
        live.renderer.meterLeft = 0.25
        live.renderer.meterRight = 0.125
        var observed = ControllerReadings()
        observed.keys = [.init(note: 48, velocity: 88, sustained: false),
                         .init(note: 60, velocity: 100, sustained: false),
                         .init(note: 64, velocity: 72, sustained: true)]
        observed.voices = [.init(note: 60, releasing: false), .init(note: 64, releasing: false),
                           .init(note: 67, releasing: true)]
        observed.cc[1] = 0
        observed.cc[64] = 127
        observed.cc[71] = 48
        observed.cc[74] = 92
        observed.bend = 9216
        observed.events = [.init(status: 176, data1: 71, data2: 48), .init(status: 176, data1: 74, data2: 92)]
        live.renderer.sustain = true
        live.renderer.heldKeys = 2
        live.renderer.sustainedKeys = 1
        live.renderer.controller = observed
        live.capture = history
        try backend.deliverSnapshot(live)
        try await until("running fixture") { model.snapshot.state == .running }
        model.pollVisualization()
        var signal = fixtureVisualization()
        for index in signal.waveformLeft.indices {
            let x = Double(index) / Double(signal.waveformLeft.count)
            let y = Float(sin(80 * x) * (0.15 + 0.08 * cos(24 * x)))
            signal.waveformLeft[index] = WaveformColumn(min: y - 0.01, max: y + 0.01)
            signal.waveformRight[index] = WaveformColumn(min: y / 2 - 0.01, max: y / 2 + 0.01)
        }
        for index in signal.bands.indices { signal.bands[index].dbfs = -14 - Float(abs(index - 7)) * 4 }
        try backend.deliverVisualization(.success(signal))
        try await until("fixture display") { model.visualization.available }
        navigation.show(.midi)
        try snapshot("controller-wide", normal)
        navigation.ccHalf = 1
        try snapshot("controller-bank-two", narrow)
        navigation.midiPage = .learn
        model.armLearn(.cutoff)
        model.poll()
        try backend.deliverSnapshot(live)
        try await until("Learn ready for movement") { model.learnStage.capture?.cursor != nil }
        observed.events.append(.init(status: 176, data1: 71, data2: 52))
        live.renderer.controller = observed
        model.poll()
        try backend.deliverSnapshot(live)
        try await until("Learn conflict visible") {
            if case .review(let draft, _) = model.learnStage { return draft.conflict == .resonance }
            return false
        }
        try snapshot("learn-swap-narrow", narrow, textSize: .accessibility2)
        model.cancelLearn()
        navigation.show(.sound)
        try snapshot("sound-running", normal)
        model.setVisualizationHeld(true)
        navigation.show(.play)
        try snapshot("play-held", normal)
        navigation.inspecting = true
        try snapshot("inspector-held-wide", CGSize(width: 1280, height: 820))
        try snapshot("inspector-held-narrow", narrow, textSize: .accessibility2)
        try require(model.visualizationHeld && model.visualization.available && model.canExportCapture,
                    "Workspace change lost held signal or capture")
        try require(backend.startRequests.count == 1 && backend.stopCount == 0 && backend.controlRequests.isEmpty,
                    "Presentation issued a session or parameter command")
        model.poll()
        try backend.deliverSnapshot(.failed, restartAllowed: false, error: "MIDI source disconnected. Reconnect and refresh.")
        try await until("fixture failure") { model.snapshot.state == .failed }
        navigation.show(.midi)
        try require(model.liveController == nil, "Failed session retained live keyboard input")
        navigation.midiPage = .connections
        try snapshot("midi-failed-large-text", normal, textSize: .accessibility2)
        try await checkMountedSession()
        print("Eleven device-free workspace layouts rendered. Mounted session navigation passed.")
    }

    @MainActor private static func checkMountedSession() async throws {
        let (model, backend) = try await runningModel()
        let navigation = ConsoleNavigation()
        let view = NSHostingView(rootView: ConsoleView(model: model, navigation: navigation))
        let window = NSWindow(contentRect: CGRect(x: 0, y: 0, width: 980, height: 820),
                              styleMask: [.borderless], backing: .buffered, defer: false)
        window.contentView = view
        view.layoutSubtreeIfNeeded()
        try await until("mounted host polling") { backend.pendingSnapshots == 1 && backend.pendingVisualizations == 1 }
        let history = CaptureStatus(frames: 48000, totalFrames: 48000, sampleRate: 48000)
        try backend.deliverVisualization(.success(fixtureVisualization()))
        try backend.deliverSnapshot(.running, capture: history)
        try await until("mounted history") { model.canExportCapture && model.visualization.available }
        model.setVisualizationHeld(true)
        for tab in [ConsoleWorkspace.sound, .midi, .play] {
            navigation.show(tab)
            navigation.inspecting = tab == .midi
            view.layoutSubtreeIfNeeded()
            try await until("host poll after navigation") { backend.pendingSnapshots == 1 }
            try backend.deliverSnapshot(.running, capture: history)
            try require(model.visualizationHeld && model.canExportCapture && backend.startRequests.count == 1 &&
                        backend.stopCount == 0 && backend.controlRequests.isEmpty, "Navigation changed the session")
        }
        window.contentView = nil
    }
}
