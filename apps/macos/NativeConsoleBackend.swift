import Foundation

// All pointer ownership and C calls are confined to this serial queue. The
// unchecked Sendable annotation applies to the wrapper, never to a DSP object.
final class NativeConsoleBackend: ConsoleBackend, @unchecked Sendable {
    private let queue = DispatchQueue(label: "art.pwl.mam.console.control", qos: .userInitiated)
    private var handle: OpaquePointer?
    private var closed = false

    init() { queue.async { self.handle = mam_console_create() } }

    private func decode<T: Decodable>(_ pointer: UnsafeMutablePointer<CChar>?, as: T.Type) -> Result<T, ConsoleFailure> {
        guard let pointer else { return .failure(ConsoleFailure(message: "The engine returned no response.")) }
        defer { mam_console_free_string(pointer) }
        do {
            let value = try JSONDecoder().decode(T.self, from: Data(String(cString: pointer).utf8))
            return .success(value)
        } catch {
            return .failure(ConsoleFailure(message: "The engine response could not be read: \(error.localizedDescription)"))
        }
    }

    func inventory(_ completion: @escaping @Sendable (Result<ConsoleInventory, ConsoleFailure>) -> Void) {
        queue.async {
            guard !self.closed else { return }
            completion(self.decode(mam_console_inventory_json(), as: ConsoleInventory.self))
        }
    }
    func parameters(_ completion: @escaping @Sendable (Result<ParameterCatalog, ConsoleFailure>) -> Void) {
        queue.async {
            guard !self.closed else { return }
            completion(self.decode(mam_console_parameters_json(), as: ParameterCatalog.self))
        }
    }
    func snapshot(_ completion: @escaping @Sendable (Result<EngineSnapshot, ConsoleFailure>) -> Void) {
        queue.async {
            guard !self.closed else { return }
            guard let handle = self.handle else {
                completion(.failure(ConsoleFailure(message: "MAM could not create its session controller.")))
                return
            }
            completion(self.decode(mam_console_snapshot_json(handle), as: EngineSnapshot.self))
        }
    }
    func start(_ request: SessionRequest, completion: @escaping @Sendable (Bool) -> Void) {
        queue.async {
            guard !self.closed, let handle = self.handle, request.parameters.count == 12 else { completion(false); return }
            let accepted = request.outputUID.withCString { uid in
                request.parameters.withUnsafeBufferPointer { parameters in
                    mam_console_start_instrument(handle, request.outputID, request.sourceID, request.channel,
                        request.cutoffCC, request.resonanceCC, request.envelopeCC, uid,
                        Int32(request.instrument.rawValue), parameters.baseAddress, UInt32(parameters.count)) != 0
                }
            }
            completion(accepted)
        }
    }
    func stop() {
        queue.async { if !self.closed, let handle = self.handle { mam_console_stop(handle) } }
    }
    func panic() {
        queue.async { if !self.closed, let handle = self.handle { mam_console_panic(handle) } }
    }
    func setParameter(_ id: Int, value: Float, completion: @escaping @Sendable (Bool) -> Void) {
        queue.async {
            guard !self.closed, let handle = self.handle, let parameterID = Int32(exactly: id) else {
                completion(false); return
            }
            completion(mam_console_set_parameter(handle, parameterID, value) != 0)
        }
    }
    func shutdown(_ completion: @escaping @Sendable () -> Void) {
        queue.async {
            if !self.closed {
                self.closed = true
                if let handle = self.handle {
                    mam_console_stop(handle)
                    mam_console_destroy(handle)
                    self.handle = nil
                }
            }
            completion()
        }
    }
}
