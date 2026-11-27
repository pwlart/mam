import Foundation

struct ConsoleFailure: Error, LocalizedError, Sendable {
    let message: String
    var errorDescription: String? { message }
}

// The native adapter owns the detached PCM behind this type-erased operation.
// Saving never asks the playing engine for another snapshot. Dropping the
// value after cancellation releases the detached data without file I/O.
struct PreparedCapture: Sendable {
    let id = UUID()
    private let write: @Sendable (String, @escaping @Sendable (Result<CaptureExportResult, ConsoleFailure>) -> Void) -> Void

    init(write: @escaping @Sendable (String, @escaping @Sendable (Result<CaptureExportResult, ConsoleFailure>) -> Void) -> Void) {
        self.write = write
    }

    func export(to url: URL, completion: @escaping @Sendable (Result<CaptureExportResult, ConsoleFailure>) -> Void) {
        write(url.path, completion)
    }
}

struct SessionRequest: Sendable {
    let outputID: UInt32
    let outputUID: String
    let sourceID: Int32
    let channel: UInt8
    let cutoffCC: UInt8
    let resonanceCC: UInt8
    let envelopeCC: UInt8
    let instrument: ConsoleInstrument
    let parameters: [Float]
    var gainDB: Float { parameters[3] }
    var cutoffHz: Float { parameters[0] }
    var resonance: Float { parameters[1] }
    var envelopeMod: Float { parameters[2] }
}

// Views and the main-actor model depend on values and commands only. A future
// supervised RPC helper can implement this boundary without changing the UI.
protocol ConsoleBackend: AnyObject, Sendable {
    func inventory(_ completion: @escaping @Sendable (Result<ConsoleInventory, ConsoleFailure>) -> Void)
    func parameters(_ completion: @escaping @Sendable (Result<ParameterCatalog, ConsoleFailure>) -> Void)
    func visualization(_ completion: @escaping @Sendable (Result<LiveVisualizationSnapshot, ConsoleFailure>) -> Void)
    func snapshot(_ completion: @escaping @Sendable (Result<EngineSnapshot, ConsoleFailure>) -> Void)
    func start(_ request: SessionRequest, completion: @escaping @Sendable (Bool) -> Void)
    func stop()
    func panic()
    func setParameter(_ id: Int, value: Float, completion: @escaping @Sendable (Bool) -> Void)
    // Positive receipts identify native requests. Zero means a legacy backend
    // accepted an untracked request; nil means rejection.
    func setParameterTracked(_ id: Int, value: Float, completion: @escaping @Sendable (UInt32?) -> Void)
    func prepareCapture(_ request: CapturePreparationRequest, completion: @escaping @Sendable (Result<PreparedCapture, ConsoleFailure>) -> Void)
    func shutdown(_ completion: @escaping @Sendable () -> Void)
}

extension ConsoleBackend {
    func visualization(_ completion: @escaping @Sendable (Result<LiveVisualizationSnapshot, ConsoleFailure>) -> Void) {
        completion(.success(.empty))
    }
    func setParameterTracked(_ id: Int, value: Float, completion: @escaping @Sendable (UInt32?) -> Void) {
        setParameter(id, value: value) { accepted in completion(accepted ? 0 : nil) }
    }
    func prepareCapture(_ request: CapturePreparationRequest, completion: @escaping @Sendable (Result<PreparedCapture, ConsoleFailure>) -> Void) {
        completion(.failure(ConsoleFailure(message: "This backend does not support audio-history export.")))
    }
}
