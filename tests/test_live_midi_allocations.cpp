#include "live/LiveMidiRenderer.hpp"
#include "AllocationWatch.hpp"
#include <doctest/doctest.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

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

TEST_CASE("live console parameter commands and full panic drain avoid C++ allocation") {
    using mam::live::LiveParameter;
    mam::live::LiveMidiRenderer renderer(48000, 512, 1, -18);
    std::array<float, 1024> output{};
    const std::array<uint8_t, 3> note{0x90, 60, 100};
    mam::testing::AllocationCounts counts;
    bool healthy = true;
    bool panicSilent = false;
    bool freshNoteActive = false;
    mam::live::LiveMidiStats panicStats;
    {
        mam::testing::AllocationWatch watch(counts);
        healthy = renderer.setParameter(LiveParameter::CutoffHz, 4000) && healthy;
        healthy = renderer.setParameter(LiveParameter::Resonance, 0.5f) && healthy;
        healthy = renderer.setParameter(LiveParameter::EnvelopeMod, 0.8f) && healthy;
        healthy = renderer.setParameter(LiveParameter::GainDb, -30) && healthy;
        healthy = !renderer.setParameter(LiveParameter::CutoffHz,
            std::numeric_limits<float>::quiet_NaN()) && healthy;
        renderer.receive(note, 1);
        // Includes the first changed-gain DSP invocation and variable blocks.
        for (uint32_t frames : {0u, 1u, 512u, 7u, 128u}) {
            healthy = renderer.renderBlock(std::span(output).first(frames * 2), frames) && healthy;
            healthy = renderer.stats().faults == 0 && healthy;
        }
        // The complete queue fits exactly; Panic deliberately discards it.
        for (size_t index = 0; index < mam::hardware::MidiInbox::capacity(); ++index)
            renderer.receive(note, 2);
        renderer.requestPanic();
        healthy = renderer.renderBlock(output, 512) && healthy;
        panicStats = renderer.stats();
        panicSilent = std::all_of(output.begin(), output.end(), [](float value) { return value == 0; });
        renderer.receive(note, 3);
        healthy = renderer.renderBlock(std::span(output).first(32), 16) && healthy;
        freshNoteActive = renderer.stats().activeNote == 60;
        renderer.requestStop();
        healthy = renderer.renderBlock(output, 512) && healthy;
        healthy = renderer.stats().faults == 0 && healthy;
    }
    CHECK(healthy);
    CHECK(counts.allocations == 0);
    CHECK(counts.deallocations == 0);
    CHECK(panicSilent);
    CHECK(panicStats.panicDiscardedMessages == mam::hardware::MidiInbox::capacity());
    CHECK(panicStats.droppedMessages == 0);
    CHECK(panicStats.heldKeys == 0);
    CHECK(panicStats.meterLeft == 0);
    CHECK(freshNoteActive);
}

TEST_CASE("live poly chords stealing controls and release avoid C++ allocation") {
    using mam::live::LiveParameter;
    mam::live::LiveMidiRenderer renderer(48000, 512, 1, -18, {}, mam::live::LiveInstrument::Poly);
    std::array<float, 1024> output{};
    const std::array<uint8_t, 6> pedal{0xb0, 64, 127, 0xe0, 127, 127};
    const std::array<uint8_t, 9> release{0xb0, 123, 0, 0xb0, 64, 0, 0xb0, 121, 0};
    mam::testing::AllocationCounts counts;
    bool healthy = true;
    bool silent = false;
    uint32_t voices = 0;
    uint64_t stolen = 0;
    {
        mam::testing::AllocationWatch watch(counts);
        for (const auto& parameter : mam::live::liveParameters)
            healthy = renderer.setParameter(parameter.id, parameter.defaultValue) && healthy;
        healthy = renderer.setParameter(LiveParameter::ReleaseMs, 5) && healthy;
        renderer.receive(pedal, 0);
        for (uint8_t note = 60; note < 72; ++note) {
            const std::array<uint8_t, 3> message{0x90, note, 120};
            renderer.receive(message, 1);
        }
        for (uint32_t frames : {0u, 1u, 512u, 7u, 128u})
            healthy = renderer.renderBlock(std::span(output).first(frames * 2), frames) && healthy;
        voices = renderer.stats().activeVoices;
        stolen = renderer.stats().stolenVoices;
        for (float waveform : {1.0f, 2.0f, 3.0f, 0.0f}) {
            healthy = renderer.setParameter(LiveParameter::Waveform, waveform) && healthy;
            healthy = renderer.setParameter(LiveParameter::Drive, waveform / 3) && healthy;
            healthy = renderer.renderBlock(output, 512) && healthy;
        }
        renderer.receive(release, 2);
        for (size_t index = 0; index < 20; ++index)
            healthy = renderer.renderBlock(output, 512) && healthy;
        silent = std::all_of(output.begin(), output.end(), [](float sample) { return sample == 0; });
        renderer.requestPanic();
        healthy = renderer.renderBlock(output, 512) && healthy;
        renderer.requestStop();
        healthy = renderer.renderBlock(output, 512) && healthy;
        healthy = renderer.stats().faults == 0 && healthy;
    }
    CHECK(healthy);
    CHECK(counts.allocations == 0);
    CHECK(counts.deallocations == 0);
    CHECK(voices == 8);
    CHECK(stolen == 4);
    CHECK(silent);
}

TEST_CASE("live audio history capture writes and parameter echoes avoid C++ allocation") {
    using namespace mam::live;
    AudioHistory history(48000, 0.01, 0.002);
    LiveMidiRenderer renderer(48000, 512, 1, -18, {}, LiveInstrument::Poly, &history);
    std::array<float, 1024> output{};
    const std::array<uint8_t, 9> chord{0x90, 60, 100, 0x90, 64, 100, 0x90, 67, 100};
    mam::testing::AllocationCounts counts;
    bool healthy = true;
    bool echoApplied = false;
    {
        mam::testing::AllocationWatch watch(counts);
        renderer.receive(chord, 0);
        healthy = renderer.setParameter(LiveParameter::CutoffHz, 3200) && healthy;
        healthy = renderer.setParameter(LiveParameter::ReleaseMs, 20) && healthy;
        for (uint32_t frames : {0u, 1u, 512u, 7u, 128u, 512u})
            healthy = renderer.renderBlock(std::span(output).first(frames * 2), frames) && healthy;
        echoApplied = renderer.stats().guiParameterValues[0] == 3200 &&
                      renderer.stats().guiParameterValues[8] == 20;
        renderer.requestPanic();
        healthy = renderer.renderBlock(output, 512) && healthy;
        renderer.requestStop();
        healthy = renderer.renderBlock(output, 512) && healthy;
        healthy = !history.captureFaulted() && history.droppedFrames() == 0 && healthy;
    }
    CHECK(healthy);
    CHECK(echoApplied);
    CHECK(counts.allocations == 0);
    CHECK(counts.deallocations == 0);
    CHECK(history.capturedFrames() == 2184);
    // Snapshot allocation is deliberately outside the callback probe.
    const auto captured = history.snapshot();
    CHECK(captured.interleaved.size() == 960);
    CHECK(std::all_of(captured.interleaved.begin(), captured.interleaved.end(),
                      [](float sample) { return sample == 0; }));
}
