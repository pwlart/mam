#include "live/LiveMidiRenderer.hpp"
#include "AllocationWatch.hpp"
#include <doctest/doctest.h>
#include <array>
#include <cmath>

TEST_CASE("live MIDI first and variable blocks receive and render without C++ allocation") {
    mam::live::LiveMidiRenderer renderer(48000, 512, 1, -18);
    std::array<float, 1024> output{};
    const std::array<uint8_t, 24> performance{
        0x90, 60, 100, 0xb0, 64, 127, 0x90, 67, 120, 0x80, 67, 0,
        0xe0, 127, 127, 0xb0, 74, 127, 0xb0, 71, 127, 0xb0, 1, 127};
    const std::array<uint8_t, 9> release{0xb0, 64, 0, 0x80, 60, 0, 0xb0, 120, 0};
    mam::testing::AllocationCounts counts;
    bool healthy = true;
    {
        mam::testing::AllocationWatch watch(counts);
        renderer.receive(performance, 1);
        for (uint32_t frames : {1u, 512u, 7u, 128u})
            healthy = renderer.renderBlock(std::span(output).first(frames * 2), frames) && healthy;
        renderer.receive(release, 2);
        healthy = renderer.renderBlock(output, 512) && healthy;
        renderer.requestStop();
        healthy = renderer.renderBlock(output, 512) && healthy;
        const auto snapshot = renderer.stats();
        healthy = snapshot.faults == 0 && healthy;
    }
    CHECK(healthy);
    CHECK(counts.allocations == 0);
    CHECK(counts.deallocations == 0);
    CHECK(std::all_of(output.begin(), output.end(), [](float x) { return std::isfinite(x) && x == 0; }));
}
