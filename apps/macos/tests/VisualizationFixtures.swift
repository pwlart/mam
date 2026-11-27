import Foundation

func fixtureVisualization(endFrame: UInt64 = 8192, dbfs: Float = -18) -> LiveVisualizationSnapshot {
    var value = LiveVisualizationSnapshot.empty
    value.available = true
    value.sampleRate = 48000
    value.endFrame = endFrame
    value.windowFrames = 8192
    value.waveformSeconds = 0.08
    value.fftSize = 8192
    value.resolutionHz = 48000.0 / 8192
    value.waveformLeft = Array(repeating: WaveformColumn(min: -0.25, max: 0.25), count: 256)
    value.waveformRight = Array(repeating: WaveformColumn(min: -0.125, max: 0.125), count: 256)
    value.bands = (0..<20).map { index in
        SpectrumBand(lowHz: 20 * pow(1000, Double(index) / 20),
                     highHz: 20 * pow(1000, Double(index + 1) / 20), dbfs: dbfs, supported: true)
    }
    return value
}
