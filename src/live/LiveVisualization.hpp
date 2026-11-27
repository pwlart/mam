#pragma once

#include "AudioHistory.hpp"
#include <array>
#include <cstdint>

namespace mam::live {

struct WaveformRange {
    float minimum = 0, maximum = 0;
};

struct VisualizationBand {
    double lowHz = 0, highHz = 0;
    float dbfs = -90;
    bool supported = false;
};

struct LiveVisualization {
    bool available = false;
    double sampleRate = 0;
    uint64_t endFrame = 0;
    uint32_t windowFrames = 0, fftSize = 0;
    double waveformSeconds = 0, resolutionHz = 0;
    std::array<WaveformRange, 256> waveformLeft{}, waveformRight{};
    std::array<VisualizationBand, 20> bands{};
};

// Power-of-two window, >=170 ms where possible, bounded to 2048..32768 frames.
// These are control/analysis-thread functions, never audio callback work.
uint32_t visualizationFrameCount(double sampleRate);

// At most the declared FFT window of finite interleaved stereo PCM. The
// waveform preserves absolute amplitude over the latest <=80 ms. Spectrum is
// Hann-windowed, one-sided stereo-averaged band power, in RMS dBFS. Opposite
// channel polarities do not cancel. This observes output; it never applies EQ.
LiveVisualization analyzeLiveVisualization(const AudioHistorySnapshot& audio);

} // namespace mam::live
