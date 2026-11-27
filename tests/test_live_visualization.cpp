#include "live/LiveVisualization.hpp"
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace {
using namespace mam::live;

AudioHistorySnapshot silence(double rate, uint32_t frames) {
    AudioHistorySnapshot result;
    result.sampleRate = rate;
    result.endFrame = result.totalFrames = 1000000;
    result.startFrame = result.endFrame - frames;
    result.interleaved.assign(static_cast<size_t>(frames) * 2, 0.0f);
    return result;
}

AudioHistorySnapshot tone(double rate, double frequency, float left, float right) {
    auto result = silence(rate, visualizationFrameCount(rate));
    for (size_t frame = 0; frame < result.interleaved.size() / 2; ++frame) {
        const float sample = static_cast<float>(std::sin(2.0 * std::numbers::pi * frequency *
                                                      static_cast<double>(frame) / rate));
        result.interleaved[frame * 2] = sample * left;
        result.interleaved[frame * 2 + 1] = sample * right;
    }
    return result;
}

size_t loudestBand(const LiveVisualization& result) {
    return static_cast<size_t>(std::max_element(result.bands.begin(), result.bands.end(),
        [](const auto& left, const auto& right) { return left.dbfs < right.dbfs; }) - result.bands.begin());
}
}

TEST_CASE("live visualization FFT size follows the rate inside fixed bounds") {
    CHECK(visualizationFrameCount(8000) == 2048);
    CHECK(visualizationFrameCount(44100) == 8192);
    CHECK(visualizationFrameCount(48000) == 8192);
    CHECK(visualizationFrameCount(96000) == 16384);
    CHECK(visualizationFrameCount(192000) == 32768);
    CHECK_THROWS_AS(visualizationFrameCount(7999), std::invalid_argument);
    CHECK_THROWS_AS(visualizationFrameCount(192001), std::invalid_argument);
    CHECK_THROWS_AS(visualizationFrameCount(std::numeric_limits<double>::quiet_NaN()), std::invalid_argument);
}

TEST_CASE("live visualization distinguishes empty history from rendered silence") {
    const auto empty = analyzeLiveVisualization(silence(48000, 0));
    CHECK_FALSE(empty.available);
    const auto result = analyzeLiveVisualization(silence(48000, 8192));
    CHECK(result.available);
    CHECK(result.sampleRate == 48000);
    CHECK(result.endFrame == 1000000);
    CHECK(result.windowFrames == 8192);
    CHECK(result.fftSize == 8192);
    CHECK(result.resolutionHz == doctest::Approx(48000.0 / 8192));
    CHECK(result.waveformSeconds == doctest::Approx(0.08));
    for (const auto& band : result.bands) {
        CHECK(band.supported);
        CHECK(band.dbfs == -90);
        CHECK(band.highHz > band.lowHz);
    }
    CHECK(result.bands.front().lowHz == doctest::Approx(20));
    CHECK(result.bands.back().highHz == doctest::Approx(20000));
    for (const auto& column : result.waveformLeft) {
        CHECK(column.minimum == 0);
        CHECK(column.maximum == 0);
    }
    for (const auto& column : result.waveformRight) {
        CHECK(column.minimum == 0);
        CHECK(column.maximum == 0);
    }
}

TEST_CASE("live visualization localizes a tone and reports band RMS dBFS at real rates") {
    for (double rate : {44100.0, 48000.0, 96000.0, 192000.0}) {
        CAPTURE(rate);
        const double resolution = rate / visualizationFrameCount(rate);
        const double frequency = std::round(1000.0 / resolution) * resolution;
        const auto input = tone(rate, frequency, 1, 1);
        const auto before = input.interleaved;
        const auto result = analyzeLiveVisualization(input);
        const auto& dominant = result.bands[loudestBand(result)];
        CHECK(dominant.lowHz <= frequency);
        CHECK(dominant.highHz > frequency);
        CHECK(dominant.dbfs == doctest::Approx(-3.0102999566).epsilon(0.005));
        double totalPower = 0;
        for (const auto& band : result.bands) totalPower += std::pow(10.0, band.dbfs / 10.0);
        CHECK(totalPower == doctest::Approx(0.5).epsilon(0.005));
        CHECK(input.interleaved == before);
    }
}

TEST_CASE("live visualization averages stereo power without antiphase cancellation") {
    const auto same = analyzeLiveVisualization(tone(48000, 1000, 0.75f, 0.75f));
    const auto opposite = analyzeLiveVisualization(tone(48000, 1000, 0.75f, -0.75f));
    const auto rightOnly = analyzeLiveVisualization(tone(48000, 1000, 0, 0.75f));
    const auto band = loudestBand(same);
    CHECK(same.bands[band].dbfs == doctest::Approx(opposite.bands[band].dbfs).epsilon(0.00001));
    CHECK(rightOnly.bands[band].dbfs - same.bands[band].dbfs ==
          doctest::Approx(-3.0102999566).epsilon(0.001));
    for (size_t index = 0; index < same.bands.size(); ++index)
        CHECK(same.bands[index].dbfs == doctest::Approx(opposite.bands[index].dbfs).epsilon(0.00001));
}

TEST_CASE("live visualization retains nominal band labels and marks unsupported Nyquist bands") {
    const auto result = analyzeLiveVisualization(tone(8000, 1000, 0.5f, 0.5f));
    size_t supported = 0, unsupported = 0;
    for (const auto& band : result.bands) {
        CHECK(std::isfinite(band.dbfs));
        CHECK(band.dbfs >= -90);
        CHECK(band.dbfs <= 0);
        if (band.lowHz >= 4000) {
            ++unsupported;
            CHECK_FALSE(band.supported);
            CHECK(band.dbfs == -90);
        } else {
            ++supported;
            CHECK(band.supported);
        }
    }
    CHECK(supported > 0);
    CHECK(unsupported > 0);
    CHECK(result.bands.back().highHz == doctest::Approx(20000));
}

TEST_CASE("live visualization min max columns preserve short transients and absolute amplitude") {
    auto input = silence(48000, 8192);
    // The waveform covers the final3840frames (80ms),15frames per column.
    const size_t start = 8192 - 3840;
    input.interleaved[10] = 3; // Outside the waveform window.
    input.interleaved[(start + 7) * 2] = 0.75f;
    input.interleaved[(start + 23) * 2 + 1] = -0.5f;
    input.interleaved[(start + 31) * 2] = -0.25f;
    input.interleaved[(start + 40) * 2 + 1] = 1.25f;
    const auto result = analyzeLiveVisualization(input);
    CHECK(result.waveformLeft[0].maximum == 0.75f);
    CHECK(result.waveformLeft[0].minimum == 0);
    CHECK(result.waveformRight[1].minimum == -0.5f);
    CHECK(result.waveformRight[1].maximum == 0);
    CHECK(result.waveformLeft[2].minimum == -0.25f);
    CHECK(result.waveformRight[2].maximum == 1.25f);
    CHECK(std::all_of(result.waveformLeft.begin(), result.waveformLeft.end(), [](const auto& column) {
        return column.minimum >= -0.25f && column.maximum <= 0.75f;
    }));
    CHECK(result.waveformSeconds == doctest::Approx(0.08));
}

TEST_CASE("live visualization partial startup window stays finite and bounded") {
    for (uint32_t frames : {1u, 7u, 255u, 512u}) {
        auto input = silence(48000, frames);
        input.interleaved[0] = 0.5f;
        const auto result = analyzeLiveVisualization(input);
        CHECK(result.available);
        CHECK(result.windowFrames == frames);
        CHECK(result.fftSize == 8192);
        CHECK(result.waveformSeconds == doctest::Approx(static_cast<double>(frames) / 48000));
        for (const auto& band : result.bands) CHECK(std::isfinite(band.dbfs));
        for (const auto& column : result.waveformLeft) {
            CHECK(std::isfinite(column.minimum));
            CHECK(std::isfinite(column.maximum));
            CHECK(column.minimum <= column.maximum);
        }
    }
}

TEST_CASE("live visualization rejects malformed or nonfinite detached PCM") {
    auto invalid = silence(48000, 8192);
    invalid.interleaved.pop_back();
    CHECK_THROWS_AS(analyzeLiveVisualization(invalid), std::invalid_argument);
    invalid = silence(48000, 8193);
    CHECK_THROWS_AS(analyzeLiveVisualization(invalid), std::invalid_argument);
    invalid = silence(48000, 8192);
    invalid.sampleRate = 0;
    CHECK_THROWS_AS(analyzeLiveVisualization(invalid), std::invalid_argument);
    invalid = silence(48000, 8192);
    invalid.interleaved[100] = std::numeric_limits<float>::quiet_NaN();
    CHECK_THROWS_AS(analyzeLiveVisualization(invalid), std::invalid_argument);
    invalid.interleaved[100] = std::numeric_limits<float>::infinity();
    CHECK_THROWS_AS(analyzeLiveVisualization(invalid), std::invalid_argument);
}
