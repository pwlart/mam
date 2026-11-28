import Foundation

// The same value supplies the legacy preset adapter, session start and portable file.
struct ConsoleControllerMap: Codable, Equatable, Sendable {
    var channel = 1
    var cutoffCC = 74
    var resonanceCC = 71
    var envelopeCC = 1

    static func isRoutableCC(_ cc: Int) -> Bool { (0..<120).contains(cc) && cc != 64 }

    var validationError: String? {
        guard (1...16).contains(channel) else { return "Choose a MIDI channel from 1 to 16." }
        let ccs = [cutoffCC, resonanceCC, envelopeCC]
        guard ccs.allSatisfy(Self.isRoutableCC) else {
            return "Choose CC numbers from 0 to 119, excluding sustain CC64."
        }
        return Set(ccs).count == 3 ? nil : "Choose a different CC number for each assignment."
    }

    private enum CodingKeys: String, CodingKey, CaseIterable {
        case format, version, channel, takeover, bindings
    }
    private struct Binding: Codable {
        let parameterID: Int
        let cc: Int
        enum CodingKeys: String, CodingKey { case parameterID = "parameter_id", cc }
        init(_ parameterID: Int, _ cc: Int) {
            self.parameterID = parameterID
            self.cc = cc
        }
        init(from decoder: Decoder) throws {
            try rejectUnknownDocumentKeys(decoder, allowed: ["parameter_id", "cc"])
            let box = try decoder.container(keyedBy: CodingKeys.self)
            parameterID = try box.decode(Int.self, forKey: .parameterID)
            cc = try box.decode(Int.self, forKey: .cc)
        }
    }

    init(channel: Int = 1, cutoffCC: Int = 74, resonanceCC: Int = 71, envelopeCC: Int = 1) {
        self.channel = channel
        self.cutoffCC = cutoffCC
        self.resonanceCC = resonanceCC
        self.envelopeCC = envelopeCC
    }

    init(from decoder: Decoder) throws {
        try rejectUnknownDocumentKeys(decoder, allowed: Set(CodingKeys.allCases.map(\.rawValue)))
        let box = try decoder.container(keyedBy: CodingKeys.self)
        guard try box.decode(String.self, forKey: .format) == "mam.controller-map",
              try box.decode(Int.self, forKey: .version) == 1,
              try box.decode(String.self, forKey: .takeover) == "direct" else {
            throw ControllerMapError("Choose a MAM version 1 controller map with direct takeover.")
        }
        channel = try box.decode(Int.self, forKey: .channel)
        let routes = try box.decode([Binding].self, forKey: .bindings).sorted { $0.parameterID < $1.parameterID }
        guard routes.map(\.parameterID) == [0, 1, 2] else {
            throw ControllerMapError("A map needs one binding each for cutoff, resonance and envelope.")
        }
        cutoffCC = routes[0].cc
        resonanceCC = routes[1].cc
        envelopeCC = routes[2].cc
        if let validationError { throw ControllerMapError(validationError) }
    }

    func encode(to encoder: Encoder) throws {
        if let validationError { throw ControllerMapError(validationError) }
        var box = encoder.container(keyedBy: CodingKeys.self)
        try box.encode("mam.controller-map", forKey: .format)
        try box.encode(1, forKey: .version)
        try box.encode(channel, forKey: .channel)
        try box.encode("direct", forKey: .takeover)
        try box.encode([Binding(0, cutoffCC), Binding(1, resonanceCC), Binding(2, envelopeCC)], forKey: .bindings)
    }
}

private struct ControllerMapError: LocalizedError {
    let errorDescription: String?
    init(_ message: String) { errorDescription = message }
}
