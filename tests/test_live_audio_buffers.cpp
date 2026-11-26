#include <doctest/doctest.h>
#include "live/LiveAudioBuffers.hpp"

#include <algorithm>
#include <array>
#include <cstddef>

using mam::live::detail::silenceLiveAudioBuffers;
using mam::live::detail::validLiveAudioBuffer;

TEST_CASE("Live audio validates stereo callback layout and capacity before a float span") {
    std::array<float, 16> samples{};
    AudioBufferList buffers{};
    buffers.mNumberBuffers = 1;
    buffers.mBuffers[0] = {2, sizeof(samples), samples.data()};
    CHECK(validLiveAudioBuffer(&buffers, 8, 8));
    CHECK_FALSE(validLiveAudioBuffer(&buffers, 9, 8));
    CHECK_FALSE(validLiveAudioBuffer(&buffers, 9, 16));
    buffers.mBuffers[0].mNumberChannels = 1;
    CHECK_FALSE(validLiveAudioBuffer(&buffers, 8, 8));
    buffers.mBuffers[0].mNumberChannels = 2;
    buffers.mBuffers[0].mData = nullptr;
    CHECK_FALSE(validLiveAudioBuffer(&buffers, 8, 8));
    CHECK(validLiveAudioBuffer(&buffers, 0, 8));
    CHECK_FALSE(validLiveAudioBuffer(nullptr, 0, 8));
    buffers.mNumberBuffers = 0;
    CHECK_FALSE(validLiveAudioBuffer(&buffers, 0, 8));
}

TEST_CASE("Live audio rejection silences oversized tail without touching surrounding storage") {
    // Prepared capacity is 8 frames; the valid CoreAudio-owned view supplies 12.
    // The old capped zeroing left frames 8..11 audible after a rejected callback.
    std::array<float, 28> guarded;
    guarded.fill(0.75f);
    AudioBufferList buffers{};
    buffers.mNumberBuffers = 1;
    buffers.mBuffers[0] = {2, 24 * sizeof(float), guarded.data() + 2};
    REQUIRE_FALSE(validLiveAudioBuffer(&buffers, 12, 8));
    silenceLiveAudioBuffers(&buffers);
    CHECK(guarded[0] == 0.75f);
    CHECK(guarded[1] == 0.75f);
    CHECK(std::all_of(guarded.begin() + 2, guarded.end() - 2, [](float value) { return value == 0; }));
    CHECK(guarded[26] == 0.75f);
    CHECK(guarded[27] == 0.75f);
}

TEST_CASE("Live audio clears supplied noninterleaved buffers on layout rejection") {
    struct TwoBuffers { UInt32 count; AudioBuffer buffers[2]; };
    static_assert(offsetof(TwoBuffers, buffers) == offsetof(AudioBufferList, mBuffers));
    std::array<float, 4> left{1, 1, 1, 1}, right{1, 1, 1, 1};
    TwoBuffers storage{2, {{1, sizeof(left), left.data()}, {1, sizeof(right), right.data()}}};
    auto* buffers = reinterpret_cast<AudioBufferList*>(&storage);
    REQUIRE_FALSE(validLiveAudioBuffer(buffers, 4, 8));
    silenceLiveAudioBuffers(buffers);
    CHECK(std::all_of(left.begin(), left.end(), [](float x) { return x == 0; }));
    CHECK(std::all_of(right.begin(), right.end(), [](float x) { return x == 0; }));
    silenceLiveAudioBuffers(nullptr);
}
