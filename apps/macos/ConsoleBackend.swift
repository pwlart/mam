import Foundation

struct ConsoleFailure: Error, LocalizedError, Sendable {
    let message: String
    var errorDescription: String? { message }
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
    func snapshot(_ completion: @escaping @Sendable (Result<EngineSnapshot, ConsoleFailure>) -> Void)
    func start(_ request: SessionRequest, completion: @escaping @Sendable (Bool) -> Void)
    func stop()
    func panic()
    func setParameter(_ id: Int, value: Float, completion: @escaping @Sendable (Bool) -> Void)
    func shutdown(_ completion: @escaping @Sendable () -> Void)
}
