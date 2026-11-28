import Foundation

enum LearnTarget: String, CaseIterable {
    case cutoff = "Cutoff", resonance = "Resonance", envelope = "Envelope"

    var key: WritableKeyPath<ConsoleControllerMap, Int> {
        switch self {
        case .cutoff: return \.cutoffCC
        case .resonance: return \.resonanceCC
        case .envelope: return \.envelopeCC
        }
    }
}

struct LearnAssignment {
    let target: LearnTarget
    let base: ConsoleControllerMap
    let cc: Int

    var previous: Int { base[keyPath: target.key] }
    var conflict: LearnTarget? {
        LearnTarget.allCases.first { $0 != target && base[keyPath: $0.key] == cc }
    }
    var replacement: ConsoleControllerMap {
        var map = base
        if let conflict { map[keyPath: conflict.key] = previous }
        map[keyPath: target.key] = cc
        return map
    }
}

struct LearnCapture {
    let id: UUID
    let target: LearnTarget
    let base: ConsoleControllerMap
    let source: Int32
    let epoch: UInt64
    let deadline: ContinuousClock.Instant
    let droppedMessages: UInt64
    let droppedChunks: UInt64
    var cursor: UInt64?
}

enum LearnStage {
    case idle
    case capture(LearnCapture)
    case review(LearnAssignment, stopRequested: Bool)

    var capture: LearnCapture? {
        guard case .capture(let capture) = self else { return nil }
        return capture
    }
    var busy: Bool {
        if case .idle = self { return false }
        return true
    }
}
