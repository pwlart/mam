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
