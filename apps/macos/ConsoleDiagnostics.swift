import Foundation

struct BuildIdentity: Codable, Sendable {
    var version: String = "unknown"
    var gitRevision: String = "unknown"
    var gitDirty: Bool? = nil
    var gitTag: String? = nil
    var component: String? = nil
    var buildType: String? = nil
    var compilerID: String? = nil
    var compilerVersion: String? = nil
    enum CodingKeys: String, CodingKey {
        case version, component, gitRevision = "git_revision", gitDirty = "git_dirty", gitTag = "git_tag"
        case buildType = "build_type", compilerID = "compiler_id", compilerVersion = "compiler_version"
    }
    var label: String {
        let configuration = buildType?.trimmingCharacters(in: .whitespacesAndNewlines)
        let build = configuration.flatMap { $0.isEmpty ? nil : $0 } ?? "Unknown build"
        let tag = gitTag.flatMap { $0.isEmpty ? nil : $0 }.map { " · " + $0 } ?? ""
        let state = gitDirty == true ? " · modified" : gitDirty == nil ? " · unverified" : ""
        return "\(version) · \(build) · \(gitRevision.prefix(12))\(tag)\(state)"
    }
    static func consoleBundle() -> BuildIdentity {
        guard let url = Bundle.main.url(forResource: "ConsoleBuildInfo", withExtension: "json"),
              let data = try? Data(contentsOf: url),
              let identity = try? JSONDecoder().decode(BuildIdentity.self, from: data) else { return BuildIdentity() }
        return identity
    }
}

struct CaptureStatus: Decodable, Sendable {
    var frames: UInt64 = 0
    var totalFrames: UInt64 = 0
    var sampleRate: Double = 0
    var droppedFrames: UInt64 = 0
    var faulted = false
    var available: Bool { frames > 0 && sampleRate > 0 }
    var seconds: Double { sampleRate > 0 ? Double(frames) / sampleRate : 0 }
    enum CodingKeys: String, CodingKey {
        case frames, faulted, totalFrames = "total_frames", sampleRate = "sample_rate", droppedFrames = "dropped_frames"
    }
}

// Sound and UI context are frozen before the destination chooser opens.
struct CapturePreparationRequest: Sendable {
    let consoleBuild: BuildIdentity
    let requestedPreset: ConsolePreset
    var pendingTargets: [Int: Float] = [:]
    func contextData() throws -> Data {
        struct Context: Encodable {
            let console_build: BuildIdentity
            let requested_preset_at_export: ConsolePreset
            let pending_control_targets_at_export: [ConsolePreset.Value]
        }
        return try JSONEncoder().encode(Context(console_build: consoleBuild,
            requested_preset_at_export: requestedPreset,
            pending_control_targets_at_export: pendingTargets.map { ConsolePreset.Value(id: $0.key, value: $0.value) }.sorted { $0.id < $1.id }))
    }
}

struct CaptureExportResult: Decodable, Sendable {
    let wavPath: String
    let metadataPath: String
    let frames: UInt64
    let sampleRate: Double
    var duration: Double { sampleRate > 0 ? Double(frames) / sampleRate : 0 }
    enum CodingKeys: String, CodingKey {
        case wavPath = "wav_path", metadataPath = "metadata_path", frames, sampleRate = "sample_rate"
    }
}
