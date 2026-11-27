import Foundation

func midiPitchName(_ note: Int) -> String {
    guard (0...127).contains(note) else { return "—" }
    let names = ["C", "C♯", "D", "D♯", "E", "F", "F♯", "G", "G♯", "A", "A♯", "B"]
    return names[note % 12] + String(note / 12 - 1)
}

struct ControllerReadings: Decodable, Sendable {
    struct Key: Decodable, Sendable {
        var note, velocity: Int
        var sustained: Bool
    }
    struct Voice: Decodable, Sendable {
        var note: Int
        var releasing: Bool
    }
    struct Event: Decodable, Sendable {
        var status, data1, data2: Int

        var summary: String {
            switch status >> 4 {
            case 8: return "Note off  " + midiPitchName(data1)
            case 9: return data2 == 0 ? "Note off  " + midiPitchName(data1) : "Note on  \(midiPitchName(data1)) · velocity \(data2)"
            case 10: return "Key pressure  \(midiPitchName(data1)) · \(data2)"
            case 11: return "CC \(data1)  ·  \(data2)"
            case 12: return "Program  \(data1)"
            case 13: return "Channel pressure  \(data1)"
            case 14: return "Pitch bend  \(data1 + (data2 << 7))"
            default: return "System reset"
            }
        }
    }
    var keys: [Key] = []
    var voices: [Voice] = []
    var cc: [Int?] = Array(repeating: nil, count: 128)
    var bend: Int?
    var events: [Event] = []
    var evicted: UInt64 = 0

    var valid: Bool {
        keys.count <= 128 && Set(keys.map(\.note)).count == keys.count &&
        keys.allSatisfy { (0...127).contains($0.note) && (1...127).contains($0.velocity) } &&
        voices.count <= 8 && voices.allSatisfy { (0...127).contains($0.note) } &&
        cc.count == 128 && cc.compactMap { $0 }.allSatisfy { (0...127).contains($0) } &&
        (bend.map { (0...16383).contains($0) } ?? true) &&
        events.count <= 16 && evicted <= UInt64.max - UInt64(events.count) && events.allSatisfy {
            ((0x80...0xef).contains($0.status) || $0.status == 0xff) &&
            (0...127).contains($0.data1) && (0...127).contains($0.data2)
        }
    }
}
