import Foundation

@MainActor
private final class LearnFixture {
    let model: ConsoleModel
    let backend: FakeConsoleBackend
    private var serial: UInt64 = 0
    var live = EngineSnapshot()

    init(clock: @escaping () -> ContinuousClock.Instant = { ContinuousClock.now }) async throws {
        (model, backend) = try await runningModel(visualizationNow: clock)
        live.state = .running
        live.renderer.controller = ControllerReadings()
        try await read([])
    }

    static func event(_ cc: Int, status: Int = 0xb0) -> ControllerReadings.Event {
        .init(status: status, data1: cc, data2: 20)
    }

    func read(_ events: [ControllerReadings.Event], evicted: UInt64 = 0) async throws {
        live.renderer.controller?.events = events
        live.renderer.controller?.evicted = evicted
        serial += 1
        live.renderer.messages = serial
        model.poll()
        try backend.deliverSnapshot(live)
        try await until("Learn monitor read") { self.model.snapshot.renderer.messages == self.serial }
    }

    func arm(_ target: LearnTarget = .cutoff) async throws {
        model.armLearn(target)
        try await read([])
        try require(model.learnStage.capture?.cursor == 0, "Learn did not establish an empty cursor")
    }

    func draft(cc: Int = 71) async throws {
        try await arm()
        try await read([Self.event(cc)])
        guard case .review(let draft, false) = model.learnStage, draft.cc == cc else {
            throw StateTestFailure(message: "Expected a captured assignment")
        }
    }

    func terminal(_ state: SessionState = .stopped, reason: String = "stopped") async throws {
        live.state = state
        live.reason = reason
        try await read([])
    }
}

extension ConsoleStateTests {
    @MainActor static func testLearnReplace() async throws {
        let f = try await LearnFixture()
        let model = f.model
        let event = LearnFixture.event
        model.poll()
        model.armLearn(.envelope)
        try await f.read([event(10, 0xb0)])
        try require(model.learnStage.capture?.cursor == nil, "Pre-arm poll primed the cursor")
        var events = [event(10, 0xb0), event(11, 0xb0)]
        try await f.read(events)
        try require(model.learnStage.capture?.cursor == 2, "Old CC captured at Arm")
        events += [event(30, 0x90), event(7, 0xb1), event(64, 0xb0), event(120, 0xb0), event(127, 0xb0)]
        try await f.read(events)
        try require(model.learnStage.capture?.cursor == UInt64(events.count), "Ignored events disturbed capture")
        try await f.read(events + [event(12, 0xb0), event(13, 0xb0)])
        guard case .review(let draft, false) = model.learnStage else { throw StateTestFailure(message: "No new CC") }
        try require(draft.cc == 12 && draft.conflict == nil && draft.target == .envelope, "Wrong candidate")
        try require(f.backend.controlRequests.isEmpty && f.backend.stopCount == 0 && f.backend.startRequests.count == 1,
                    "Capture issued a transport or parameter command")
        model.stop()
        try await f.terminal()
        model.applyLearn()
        try require(model.makePreset().envelopeCC == 12, "Sound preset lost the learned assignment")
        let map = try JSONDecoder().decode(ConsoleControllerMap.self, from: JSONEncoder().encode(model.controllerMap))
        try require(map.envelopeCC == 12, "Map file lost the learned assignment")
        model.start()
        try require(f.backend.startRequests.last?.envelopeCC == 12, "Next Start lost the learned assignment")
    }

    @MainActor static func testLearnSwap() async throws {
        let f = try await LearnFixture()
        let model = f.model
        let original = model.controllerMap
        try await f.draft()
        guard case .review(let draft, _) = model.learnStage else { throw StateTestFailure(message: "No swap draft") }
        try require(draft.conflict == .resonance && draft.previous == 74, "Conflict owner or old CC missing")
        model.applyLearn()
        model.stop()
        model.applyLearn()
        try await f.terminal(.stopping, reason: "")
        model.applyLearn()
        try require(model.controllerMap == original && !model.canApplyLearn, "Swap applied before Stop completed")
        try await f.terminal()
        try require(model.canApplyLearn, "Could not confirm after Stop")
        model.applyLearn()
        try require(model.controllerMap.cutoffCC == 71 && model.controllerMap.resonanceCC == 74 &&
                    model.controllerMap.validationError == nil && model.canUndoLearn, "Swap incomplete")
        model.undoLearn()
        try require(model.controllerMap == original && !model.canUndoLearn, "Undo did not restore both routes once")
    }

    @MainActor static func testLearnHistory() async throws {
        let f = try await LearnFixture()
        let model = f.model
        let notes = Array(repeating: LearnFixture.event(60, status: 0x90), count: 16)
        model.armLearn(.cutoff)
        try await f.read(notes, evicted: 8)
        try await f.read(Array(notes.dropFirst()) + [LearnFixture.event(17)], evicted: 9)
        guard case .review(let draft, _) = model.learnStage, draft.cc == 17 else {
            throw StateTestFailure(message: "Lossless rolling window did not capture")
        }
        model.cancelLearn()
        model.armLearn(.cutoff)
        try await f.read(notes, evicted: 9)
        try await f.read(notes, evicted: 26)
        try require(!model.learnStage.busy, "Skipped events did not cancel")
        model.armLearn(.cutoff)
        try await f.read(notes, evicted: 26)
        try await f.read([])
        try require(!model.learnStage.busy, "Rewound event cursor did not cancel")
        try await f.arm()
        f.live.renderer.droppedInputChunks += 1
        try await f.read([LearnFixture.event(11)])
        try require(!model.learnStage.busy && model.controllerMap == ConsoleControllerMap(), "Lost input produced a draft")
    }

    @MainActor static func testLearnSystemReset() async throws {
        let f = try await LearnFixture()
        let reset = ControllerReadings.Event(status: 0xff, data1: 0, data2: 0)
        let knob = LearnFixture.event(17)
        let note = LearnFixture.event(60, status: 0x90)

        // The monitor can deliver a reset and the first eligible CC in a single poll.
        for batch in [[reset], [note, reset, knob]] {
            try await f.arm()
            try await f.read(batch)
            try require(!f.model.learnStage.busy && f.model.learnMessage.contains("System Reset"),
                        "A MIDI System Reset before the first knob must cancel Learn")
            try require(f.model.learnUndo == nil && f.model.controllerMap == ConsoleControllerMap(),
                        "System Reset changed the route or created an undo")
        }

        // Reset before the cursor belongs to an earlier interaction. A reset
        // after the captured knob is outside capture, regardless of polling rate.
        f.model.armLearn(.resonance)
        try await f.read([reset])
        try require(f.model.learnStage.capture?.cursor == 1, "Historical reset cancelled a fresh arm")
        try await f.read([reset, knob, reset])
        guard case .review(let draft, false) = f.model.learnStage,
              draft.target == .resonance && draft.cc == 17 else {
            throw StateTestFailure(message: "The first eligible knob before reset must win")
        }
    }

    @MainActor static func testLearnTimeout() async throws {
        var time = ContinuousClock.now
        let f = try await LearnFixture(clock: { time })
        let model = f.model
        try await f.arm()
        model.poll()
        model.cancelLearn()
        model.armLearn(.resonance)
        try await f.read([LearnFixture.event(32)])
        try require(model.learnStage.capture?.cursor == nil, "Cancelled capture's read reached the new arm")
        try await f.read([LearnFixture.event(32)])
        model.poll()
        time = time.advanced(by: .seconds(10))
        model.poll()
        try require(!model.learnStage.busy && model.learnMessage.contains("timed out"), "Busy poll blocked timeout")
        try await f.read([LearnFixture.event(33)])
        try await f.arm()
        try await f.read([LearnFixture.event(74)])
        try require(!model.learnStage.busy && model.learnMessage.contains("already") && model.learnUndo == nil,
                    "Identical assignment created a draft or undo")
        try await f.draft()
        model.cancelLearn()
        try require(!model.learnStage.busy && model.controllerMap == ConsoleControllerMap(), "Cancel committed draft")
        try await f.arm()
        model.stop()
        try require(!model.learnStage.busy, "Stop kept a pending capture")
    }

    @MainActor static func testLearnInvalidation() async throws {
        let interrupted = try await LearnFixture()
        try await interrupted.draft()
        try await interrupted.terminal()
        try require(!interrupted.model.learnStage.busy, "Unexpected Stop preserved draft")
        let failed = try await LearnFixture()
        try await failed.draft()
        failed.model.stop()
        try await failed.terminal(.failed, reason: "device_or_runtime_error")
        try require(!failed.model.learnStage.busy, "Failure racing Stop preserved draft")
        let missing = try await LearnFixture()
        try await missing.draft()
        missing.live.renderer.controller = nil
        try await missing.read([])
        try require(!missing.model.learnStage.busy, "Disappearing observation preserved draft")
        for change in ["source", "map", "start", "preset"] {
            let f = try await LearnFixture()
            try await f.draft()
            f.model.stop()
            try await f.terminal()
            switch change {
            case "source": f.model.selectMIDI(0)
            case "map": f.model.controllerMap.envelopeCC = 13
            case "start": f.model.start()
            default: f.model.applyPreset(f.model.makePreset())
            }
            try require(!f.model.learnStage.busy && !f.model.canApplyLearn, "Draft survived changed " + change)
        }
    }
}
