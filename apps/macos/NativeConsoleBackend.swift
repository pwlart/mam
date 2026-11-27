import Foundation

// This detached object is transferred exactly once to the export queue.
private final class DetachedCapture: @unchecked Sendable {
    let handle: OpaquePointer
    init(_ handle: OpaquePointer) { self.handle = handle }
    deinit { mam_capture_destroy(handle) }
}

// All pointer ownership and C calls are confined to this serial queue. The
// unchecked Sendable annotation applies to the wrapper, never to a DSP object.
final class NativeConsoleBackend: ConsoleBackend, @unchecked Sendable {
    private let queue = DispatchQueue(label: "art.pwl.mam.console.control", qos: .userInitiated)
    private let exportQueue = DispatchQueue(label: "art.pwl.mam.console.export", qos: .utility)
    private let exports = DispatchGroup()
    private var exportBusy = false
    private var handle: OpaquePointer?
    private var closed = false

    init() { queue.async { self.handle = mam_console_create() } }

    private func decode<T: Decodable>(_ pointer: UnsafeMutablePointer<CChar>?, as: T.Type) -> Result<T, ConsoleFailure> {
        guard let pointer else { return .failure(ConsoleFailure(message: "The engine returned no response.")) }
        defer { mam_console_free_string(pointer) }
        do {
            let data = Data(String(cString: pointer).utf8)
            if let response = try JSONSerialization.jsonObject(with: data) as? [String: Any],
               response["status"] as? String == "error" {
                return .failure(ConsoleFailure(message: response["error"] as? String ?? "The engine operation failed."))
            }
            let value = try JSONDecoder().decode(T.self, from: data)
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
    func visualization(_ completion: @escaping @Sendable (Result<LiveVisualizationSnapshot, ConsoleFailure>) -> Void) {
        queue.async {
            guard !self.closed, let handle = self.handle else {
                completion(.failure(ConsoleFailure(message: "Signal analysis is unavailable.")))
                return
            }
            // A bounded recent window is analyzed on this control queue. No
            // analysis, JSON or UI work is added to the audio callback.
            completion(self.decode(mam_console_visualization_json(handle), as: LiveVisualizationSnapshot.self))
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
    func setParameterTracked(_ id: Int, value: Float, completion: @escaping @Sendable (UInt32?) -> Void) {
        queue.async {
            guard !self.closed, let handle = self.handle, let parameterID = Int32(exactly: id) else {
                completion(nil); return
            }
            let token = mam_console_set_parameter_tracked(handle, parameterID, value)
            completion(token == 0 ? nil : token)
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
            self.exports.notify(queue: self.queue, execute: completion)
        }
    }

    func prepareCapture(_ request: CapturePreparationRequest,
                        completion: @escaping @Sendable (Result<PreparedCapture, ConsoleFailure>) -> Void) {
        queue.async {
            guard !self.closed, !self.exportBusy, let handle = self.handle else {
                completion(.failure(ConsoleFailure(message: "Capture is unavailable or an export is already running.")))
                return
            }
            do {
                let context = String(decoding: try request.contextData(), as: UTF8.self)
                guard let pointer = context.withCString({ mam_console_capture(handle, $0) }) else {
                    completion(.failure(ConsoleFailure(message: "The recent audio could not be copied.")))
                    return
                }
                let captured = DetachedCapture(pointer)
                if let error = mam_capture_error(pointer) {
                    completion(.failure(ConsoleFailure(message: String(cString: error))))
                    return
                }
                // Own immutable PCM before showing any destination dialog.
                completion(.success(PreparedCapture(write: { path, reply in
                    self.writeCapture(captured, path: path, completion: reply)
                })))
            } catch {
                completion(.failure(ConsoleFailure(message: "Capture context could not be prepared: \(error.localizedDescription)")))
            }
        }
    }

    private func writeCapture(_ captured: DetachedCapture, path: String,
                              completion: @escaping @Sendable (Result<CaptureExportResult, ConsoleFailure>) -> Void) {
        queue.async {
            guard !self.closed, !self.exportBusy else {
                completion(.failure(ConsoleFailure(message: "Capture export is unavailable or already running.")))
                return
            }
            self.exportBusy = true
            self.exports.enter()
            self.exportQueue.async {
                // No session/engine handle is used on this disk-I/O queue.
                let result: Result<CaptureExportResult, ConsoleFailure> = path.withCString {
                    self.decode(mam_capture_export(captured.handle, $0), as: CaptureExportResult.self)
                }
                self.queue.async {
                    self.exportBusy = false
                    completion(result)
                    self.exports.leave()
                }
            }
        }
    }
}
