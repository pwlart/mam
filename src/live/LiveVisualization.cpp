#include "LiveVisualization.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <numbers>
#include <stdexcept>
#include <vector>

namespace mam::live {
namespace {
using Complex = std::complex<double>;

// Iterative radix-2 FFT on bounded, owned analysis storage. No external plan,
// shared state, callback allocation or audio mutation is involved.
void fft(std::vector<Complex>& values) {
    const size_t size = values.size();
    for (size_t index = 1, reversed = 0; index < size; ++index) {
        size_t bit = size >> 1;
        for (; reversed & bit; bit >>= 1) reversed ^= bit;
        reversed ^= bit;
        if (index < reversed) std::swap(values[index], values[reversed]);
    }
    for (size_t length = 2; length <= size; length *= 2) {
        const double angle = -2.0 * std::numbers::pi / static_cast<double>(length);
        const Complex step(std::cos(angle), std::sin(angle));
        for (size_t start = 0; start < size; start += length) {
            Complex rotation(1, 0);
            for (size_t offset = 0; offset < length / 2; ++offset) {
                const auto even = values[start + offset];
                const auto odd = values[start + offset + length / 2] * rotation;
                values[start + offset] = even + odd;
                values[start + offset + length / 2] = even - odd;
                rotation *= step;
            }
        }
    }
}

void waveform(const AudioHistorySnapshot& audio, LiveVisualization& result) {
    const auto count = std::min(result.windowFrames,
        static_cast<uint32_t>(std::ceil(audio.sampleRate * 0.080)));
    const auto start = result.windowFrames - count;
    result.waveformSeconds = static_cast<double>(count) / audio.sampleRate;
    for (size_t column = 0; column < result.waveformLeft.size(); ++column) {
        const auto first = start + static_cast<uint32_t>(column * count / result.waveformLeft.size());
        const auto end = std::min(result.windowFrames, std::max(first + 1,
            start + static_cast<uint32_t>((column + 1) * count / result.waveformLeft.size())));
        WaveformRange left{audio.interleaved[first * 2], audio.interleaved[first * 2]};
        WaveformRange right{audio.interleaved[first * 2 + 1], audio.interleaved[first * 2 + 1]};
        for (uint32_t frame = first + 1; frame < end; ++frame) {
            left.minimum = std::min(left.minimum, audio.interleaved[frame * 2]);
            left.maximum = std::max(left.maximum, audio.interleaved[frame * 2]);
            right.minimum = std::min(right.minimum, audio.interleaved[frame * 2 + 1]);
            right.maximum = std::max(right.maximum, audio.interleaved[frame * 2 + 1]);
        }
        result.waveformLeft[column] = left;
        result.waveformRight[column] = right;
    }
}
}

uint32_t visualizationFrameCount(double sampleRate) {
    if (!std::isfinite(sampleRate) || sampleRate < 8000 || sampleRate > 192000)
        throw std::invalid_argument("Visualization sample rate must be 8000..192000 Hz");
    return std::clamp(std::bit_ceil(static_cast<uint32_t>(std::ceil(sampleRate * 0.170))),
                      uint32_t{2048}, uint32_t{32768});
}

LiveVisualization analyzeLiveVisualization(const AudioHistorySnapshot& audio) {
    const auto size = visualizationFrameCount(audio.sampleRate);
    if (audio.interleaved.size() % 2 != 0 || audio.interleaved.size() > static_cast<size_t>(size) * 2 ||
        audio.endFrame < audio.startFrame || audio.endFrame - audio.startFrame != audio.interleaved.size() / 2)
        throw std::invalid_argument("Visualization requires a bounded complete stereo frame window");
    if (!std::all_of(audio.interleaved.begin(), audio.interleaved.end(), [](float sample) { return std::isfinite(sample); }))
        throw std::invalid_argument("Visualization cannot analyze nonfinite samples");
    LiveVisualization result;
    if (audio.interleaved.empty()) return result;
    result.available = true;
    result.sampleRate = audio.sampleRate;
    result.endFrame = audio.endFrame;
    result.windowFrames = static_cast<uint32_t>(audio.interleaved.size() / 2);
    result.fftSize = size;
    result.resolutionHz = audio.sampleRate / size;
    waveform(audio, result);

    std::vector<Complex> left(size), right(size);
    double windowEnergy = 0;
    for (uint32_t index = 0; index < result.windowFrames; ++index) {
        // A rectangular window is the useful limit for the first 1..3 frames;
        // otherwise use a periodic Hann over the actual (possibly short) input.
        const double window = result.windowFrames < 4 ? 1.0 :
            0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * index / result.windowFrames);
        windowEnergy += window * window;
        left[index] = static_cast<double>(audio.interleaved[index * 2]) * window;
        right[index] = static_cast<double>(audio.interleaved[index * 2 + 1]) * window;
    }
    fft(left);
    fft(right);
    const double normalization = static_cast<double>(size) * windowEnergy;
    const double nyquist = audio.sampleRate / 2;
    for (size_t index = 0; index < result.bands.size(); ++index) {
        auto& band = result.bands[index];
        band.lowHz = 20.0 * std::pow(1000.0, static_cast<double>(index) / 20.0);
        band.highHz = index + 1 == result.bands.size() ? 20000.0 :
            20.0 * std::pow(1000.0, static_cast<double>(index + 1) / 20.0);
        const double upper = std::min(band.highHz, nyquist);
        if (band.lowHz >= upper) continue;
        double power = 0;
        for (uint32_t bin = 0; bin <= size / 2; ++bin) {
            const double center = bin * result.resolutionHz;
            const double low = std::max(0.0, center - result.resolutionHz / 2);
            const double high = std::min(nyquist, center + result.resolutionHz / 2);
            const double overlap = std::min(high, upper) - std::max(low, band.lowHz);
            if (overlap <= 0 || high <= low) continue;
            band.supported = true;
            const double sided = bin == 0 || bin == size / 2 ? 1.0 : 2.0;
            const double energy = sided * (std::norm(left[bin]) + std::norm(right[bin])) * 0.5 / normalization;
            power += energy * overlap / (high - low);
        }
        if (power > 0)
            band.dbfs = static_cast<float>(std::clamp(10.0 * std::log10(power), -90.0, 0.0));
    }
    return result;
}

} // namespace mam::live
