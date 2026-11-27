import Foundation

enum ConsoleDocumentFile {
    static func read<Document: Decodable>(_ type: Document.Type, from url: URL) throws -> Document {
        let file = try FileHandle(forReadingFrom: url)
        defer { try? file.close() }
        let data = try file.read(upToCount: 65_537) ?? Data()
        guard data.count <= 65_536 else {
            throw CocoaError(.fileReadTooLarge, userInfo: [NSLocalizedDescriptionKey: "File exceeds 64 KB."])
        }
        return try JSONDecoder().decode(type, from: data)
    }

    static func write<Document: Encodable>(_ document: Document, to url: URL) throws {
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
        try encoder.encode(document).write(to: url, options: .atomic)
    }
}
