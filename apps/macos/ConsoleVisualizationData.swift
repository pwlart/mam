import Foundation

struct WaveformColumn: Codable, Sendable {
    var min: Float
    var max: Float
    var valid: Bool { min.isFinite && max.isFinite && min <= max }
}

struct SpectrumBand: Codable, Sendable {
    var lowHz: Double
    var highHz: Double
    var dbfs: Float
    var supported: Bool
    enum CodingKeys: String, CodingKey {
        case lowHz = "low_hz", highHz = "high_hz", dbfs, supported
    }
}

// Read-only signal telemetry. Waveform levels keep their physical amplitude;
// the frequency bars describe measured energy, not an equalizer setting.
struct LiveVisualizationSnapshot: Codable, Sendable {
    var schemaVersion = 1
    var available = false
    var sampleRate: Double = 0
    var endFrame: UInt64 = 0
    var windowFrames: UInt32 = 0
    var waveformSeconds: Double = 0
    var waveformLeft: [WaveformColumn] = []
    var waveformRight: [WaveformColumn] = []
    var bands: [SpectrumBand] = []
    var fftSize: UInt32 = 0
    var resolutionHz: Double = 0
    static let empty = LiveVisualizationSnapshot()

    var audioSeconds: Double { available && sampleRate > 0 ? Double(endFrame) / sampleRate : 0 }
    var waveformPeak: Float {
        (waveformLeft + waveformRight).reduce(0) { max($0, abs($1.min), abs($1.max)) }
    }
    enum CodingKeys: String, CodingKey {
        case schemaVersion = "schema_version", available, sampleRate = "sample_rate"
        case endFrame = "end_frame", windowFrames = "window_frames", waveformSeconds = "waveform_seconds"
        case waveformLeft = "waveform_left", waveformRight = "waveform_right", bands
        case fftSize = "fft_size", resolutionHz = "resolution_hz"
    }

    var valid: Bool {
        guard schemaVersion == 1 else { return false }
        if !available {
            return sampleRate == 0 && endFrame == 0 && windowFrames == 0 && waveformSeconds == 0 &&
                waveformLeft.isEmpty && waveformRight.isEmpty && bands.isEmpty && fftSize == 0 && resolutionHz == 0
        }
        guard sampleRate.isFinite, (8000...192000).contains(sampleRate),
              (2048...32768).contains(fftSize), fftSize & (fftSize - 1) == 0,
              windowFrames > 0, windowFrames <= fftSize, endFrame >= UInt64(windowFrames),
              waveformSeconds.isFinite, waveformSeconds > 0, waveformSeconds <= 0.081,
              waveformSeconds <= Double(windowFrames) / sampleRate + 0.000001,
              resolutionHz.isFinite, abs(resolutionHz - sampleRate / Double(fftSize)) < 0.000001,
              waveformLeft.count == 256, waveformRight.count == 256,
              waveformLeft.allSatisfy(\.valid), waveformRight.allSatisfy(\.valid), bands.count == 20 else { return false }
        var previousHigh: Double = 20
        for band in bands {
            guard band.lowHz.isFinite, band.highHz.isFinite, band.dbfs.isFinite,
                  band.lowHz >= 19.999, band.highHz <= 20000.001, band.highHz > band.lowHz,
                  abs(band.lowHz - previousHigh) < 0.001,
                  (-90...0).contains(band.dbfs), band.lowHz < sampleRate / 2 || !band.supported,
                  band.supported || band.dbfs == -90 else { return false }
            previousHigh = band.highHz
        }
        return abs(previousHigh - 20000) < 0.001
    }
}

// Visual gain only: no sample, meter or spectrum value is rewritten. The
// observed audio cursor supplies elapsed time, so Hold also holds this scale.
struct WaveformAutoScale: Sendable {
    private static let fallbackZoom: Double = 4
    private static let minimumPeak: Double = 0.00001
    private static let maximumZoom: Double = 256
    private var lastFrame: UInt64?
    private var lastRate: Double?
    private var gain = fallbackZoom
    private var hasSignalReference = false

    mutating func observe(_ snapshot: LiveVisualizationSnapshot) {
        guard snapshot.available else { self = Self(); return }
        guard let peak = usablePeak(snapshot) else { return }
        if startsStream(snapshot) {
            gain = peak >= Self.minimumPeak ? target(for: peak) : Self.fallbackZoom
            hasSignalReference = peak >= Self.minimumPeak
            lastFrame = snapshot.endFrame
            lastRate = snapshot.sampleRate
            return
        }
        let elapsed = Double(snapshot.endFrame - (lastFrame ?? snapshot.endFrame)) / snapshot.sampleRate
        lastFrame = snapshot.endFrame
        // Silence and near-zero noise do not drive increasing magnification.
        guard peak >= Self.minimumPeak else { return }
        let desired = target(for: peak)
        if !hasSignalReference || desired < gain {
            gain = desired
        } else {
            // Immediate reduction protects louder transients; a one-second
            // release time constant avoids chasing every small amplitude dip.
            gain += (desired - gain) * (1 - exp(-elapsed))
        }
        hasSignalReference = true
    }

    func zoom(for snapshot: LiveVisualizationSnapshot) -> Double {
        guard snapshot.available else { return Self.fallbackZoom }
        guard let peak = usablePeak(snapshot) else { return gain }
        if startsStream(snapshot) || !hasSignalReference {
            return peak >= Self.minimumPeak ? target(for: peak) : Self.fallbackZoom
        }
        // SwiftUI can draw a fresh snapshot before its onChange observation.
        // Keep that first frame useful and protect against a louder transient.
        return peak >= Self.minimumPeak ? min(gain, target(for: peak)) : gain
    }

    private func startsStream(_ snapshot: LiveVisualizationSnapshot) -> Bool {
        guard let frame = lastFrame, let rate = lastRate else { return true }
        return rate != snapshot.sampleRate || snapshot.endFrame < frame
    }

    private func usablePeak(_ snapshot: LiveVisualizationSnapshot) -> Double? {
        guard snapshot.sampleRate.isFinite, snapshot.sampleRate > 0 else { return nil }
        let peak = Double(snapshot.waveformPeak)
        return peak.isFinite && peak >= 0 ? peak : nil
    }

    private func target(for peak: Double) -> Double {
        min(Self.maximumZoom, max(1, 0.8 / peak))
    }
}
