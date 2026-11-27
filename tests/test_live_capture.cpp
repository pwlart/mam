#include "live/LiveMidiRenderer.hpp"
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <barrier>
#include <bit>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {
using namespace mam::live;

void send(LiveMidiRenderer& renderer, std::initializer_list<uint8_t> bytes) {
    renderer.receive(std::span<const uint8_t>(bytes.begin(), bytes.size()), 0);
}

bool bitEqual(std::span<const float> a, std::span<const float> b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::bit_cast<uint32_t>(a[i]) != std::bit_cast<uint32_t>(b[i])) return false;
    return true;
}
}

TEST_CASE("live capture retains exact output PCM across controls panic stop and wrap") {
    for (double rate : {44100.0, 48000.0}) {
        for (auto instrument : {LiveInstrument::Acid, LiveInstrument::Poly}) {
            AudioHistory history(rate, 0.01, 0.002);
            LiveMidiRenderer captured(rate, 128, 1, -18, {}, instrument, &history);
            LiveMidiRenderer reference(rate, 128, 1, -18, {}, instrument);
            std::array<float, 288> output{}, expected{};
            std::vector<float> complete;
            REQUIRE(captured.renderBlock({}, 0));
            CHECK(history.capturedFrames() == 0);
            constexpr std::array<uint32_t, 7> blocks{1, 128, 7, 64, 128, 128, 128};
            for (size_t i = 0; i < blocks.size(); ++i) {
                for (auto* renderer : {&captured, &reference}) {
                    if (i == 0) send(*renderer, {0x90, 60, 100, 0x90, 64, 100, 0x90, 67, 100});
                    if (i == 2) REQUIRE(renderer->setParameter(LiveParameter::CutoffHz, 3200));
                    if (i == 3) send(*renderer, {0x80, 64, 0});
                    if (i == 4) renderer->requestPanic();
                    if (i == 5) send(*renderer, {0x90, 72, 110});
                    if (i == 6) renderer->requestStop();
                }
                output.fill(17);
                expected.fill(17);
                REQUIRE(captured.renderBlock(output, blocks[i]));
                REQUIRE(reference.renderBlock(expected, blocks[i]));
                CHECK(bitEqual(output, expected));
                const auto valid = std::span<const float>(output).first(static_cast<size_t>(blocks[i]) * 2);
                complete.insert(complete.end(), valid.begin(), valid.end());
                if (i == 4 || i == 6)
                    CHECK(std::all_of(valid.begin(), valid.end(), [](float x) { return x == 0; }));
            }
            CHECK(history.capturedFrames() == 584);
            const auto snapshot = history.snapshot();
            const size_t retainedFrames = rate == 44100 ? 441 : 480;
            CHECK(snapshot.endFrame == 584);
            CHECK(snapshot.startFrame == 584 - retainedFrames);
            CHECK(snapshot.sampleRate == rate);
            CHECK(bitEqual(snapshot.interleaved, std::span<const float>(complete).last(retainedFrames * 2)));
            CHECK_FALSE(snapshot.captureFaulted);
            CHECK(captured.stats().faults == 0);
        }
    }
}

TEST_CASE("live capture rejects mismatched rates before callbacks") {
    AudioHistory history(48000, 0.01, 0.002);
    CHECK_THROWS_AS((LiveMidiRenderer{44100, 128, 1, -18, {}, LiveInstrument::Acid, &history}),
                    std::invalid_argument);
}

TEST_CASE("live capture never reads an invalid oversized or undersized render span") {
    for (bool oversized : {false, true}) {
        AudioHistory history(48000, 0.01, 0.002);
        LiveMidiRenderer renderer(48000, 128, 1, -18, {}, LiveInstrument::Poly, &history);
        std::array<float, 256> output{};
        send(renderer, {0x90, 60, 100});
        REQUIRE(renderer.renderBlock(output, 128));
        const auto before = history.snapshot();
        // A size guard must run before history's output.first(frames*2).
        if (oversized) CHECK_FALSE(renderer.renderBlock(output, 129));
        else CHECK_FALSE(renderer.renderBlock(std::span(output).first(3), 2));
        const auto after = history.snapshot();
        CHECK(bitEqual(before.interleaved, after.interleaved));
        CHECK(after.endFrame == 128);
        CHECK_FALSE(history.captureFaulted());
        CHECK(renderer.stats().faults == 1);
    }
}

TEST_CASE("live capture failure preserves sound and never stops the renderer") {
    AudioHistory history(48000, 0.01, 0.002);
    LiveMidiRenderer captured(48000, 128, 1, -18, {}, LiveInstrument::Poly, &history);
    LiveMidiRenderer reference(48000, 128, 1, -18, {}, LiveInstrument::Poly);
    std::array<float, 256> output{}, expected{};
    for (auto* renderer : {&captured, &reference}) send(*renderer, {0x90, 60, 100});
    REQUIRE(captured.renderBlock(output, 128));
    REQUIRE(reference.renderBlock(expected, 128));
    const auto before = history.snapshot();
    // Deliberately fault only the diagnostic ring, between callback invocations.
    CHECK_FALSE(history.write({}, 1));
    for (int i = 0; i < 8; ++i) {
        REQUIRE(captured.renderBlock(output, 128));
        REQUIRE(reference.renderBlock(expected, 128));
        CHECK(bitEqual(output, expected));
    }
    const auto after = history.snapshot();
    CHECK(bitEqual(before.interleaved, after.interleaved));
    CHECK(after.endFrame == 128);
    CHECK(after.droppedFrames == 1025);
    CHECK(after.captureFaulted);
    CHECK(captured.stats().faults == 0);
    CHECK_FALSE(captured.stats().stopped);
    CHECK(std::any_of(output.begin(), output.end(), [](float sample) { return sample != 0; }));
}

TEST_CASE("live GUI parameter echo waits for consumption and survives a MIDI override") {
    for (auto instrument : {LiveInstrument::Acid, LiveInstrument::Poly}) {
        LiveMidiRenderer renderer(48000, 128, 1, -18, {}, instrument);
        std::array<float, 256> output{};
        auto status = renderer.stats();
        for (float value : status.guiParameterValues) CHECK(std::isnan(value));
        REQUIRE(renderer.setParameter(LiveParameter::CutoffHz, 1800));
        REQUIRE(renderer.setParameter(LiveParameter::CutoffHz, 2400));
        REQUIRE(renderer.setParameter(LiveParameter::Drive, 0.4f));
        CHECK(std::isnan(renderer.stats().guiParameterValues[0]));
        REQUIRE(renderer.renderBlock({}, 0));
        CHECK(std::isnan(renderer.stats().guiParameterValues[0]));
        send(renderer, {0xb0, 74, 127, 0x90, 60, 100});
        REQUIRE(renderer.renderBlock(output, 128));
        status = renderer.stats();
        CHECK(status.guiParameterValues[0] == 2400);
        CHECK(status.guiParameterValues[10] == 0.4f);
        CHECK(status.parameterValues[0] == 8000); // MIDI wins this callback's target.
        CHECK(status.parameterValues[10] == 0.4f);
        send(renderer, {0xb0, 74, 0});
        REQUIRE(renderer.renderBlock(output, 128));
        CHECK(renderer.stats().parameterValues[0] == 80);
        CHECK(renderer.stats().guiParameterValues[0] == 2400); // GUI consumption is not a CC echo.
        REQUIRE(renderer.setParameter(LiveParameter::CutoffHz, 3600));
        CHECK(renderer.stats().guiParameterValues[0] == 2400);
        REQUIRE(renderer.renderBlock(output, 128));
        CHECK(renderer.stats().guiParameterValues[0] == 3600);
        CHECK(renderer.stats().parameterValues[0] == 3600);
    }
}

TEST_CASE("live captured output proves a consumed gain edit changes actual samples") {
    AudioHistory history(48000, 0.1, 0.02);
    LiveMidiRenderer edited(48000, 128, 1, -18, {}, LiveInstrument::Poly, &history);
    LiveMidiRenderer reference(48000, 128, 1, -18, {}, LiveInstrument::Poly);
    std::array<float, 256> output{}, expected{};
    for (auto* renderer : {&edited, &reference}) {
        REQUIRE(renderer->setParameter(LiveParameter::Waveform, 3));
        REQUIRE(renderer->setParameter(LiveParameter::Sustain, 1));
        send(*renderer, {0x90, 60, 100});
    }
    for (int i = 0; i < 30; ++i) {
        REQUIRE(edited.renderBlock(output, 128));
        REQUIRE(reference.renderBlock(expected, 128));
        CHECK(bitEqual(output, expected));
    }
    REQUIRE(edited.setParameter(LiveParameter::GainDb, -36));
    const auto beforeEcho = edited.stats().guiParameterValues[3];
    CHECK(std::isnan(beforeEcho));
    for (int i = 0; i < 30; ++i) {
        REQUIRE(edited.renderBlock(output, 128));
        REQUIRE(reference.renderBlock(expected, 128));
    }
    CHECK(edited.stats().guiParameterValues[3] == -36);
    CHECK_FALSE(bitEqual(output, expected));
    double editedEnergy = 0, referenceEnergy = 0;
    for (size_t i = 0; i < output.size(); ++i) {
        editedEnergy += output[i] * output[i];
        referenceEnergy += expected[i] * expected[i];
    }
    REQUIRE(referenceEnergy > 0);
    CHECK(editedEnergy < referenceEnergy * 0.02); // -18 dB change settles below -17 dB in power.
    const auto snapshot = history.snapshot();
    REQUIRE(snapshot.interleaved.size() >= output.size());
    CHECK(bitEqual(std::span<const float>(snapshot.interleaved).last(output.size()), output));
}

TEST_CASE("live parameter tokens distinguish repeated same-value requests after MIDI override") {
    LiveMidiRenderer renderer(48000, 128, 1, -18);
    std::array<float, 256> output{};
    REQUIRE(renderer.setParameter(LiveParameter::CutoffHz, 2400, 1));
    REQUIRE(renderer.renderBlock(output, 128));
    CHECK(renderer.stats().parameterRevisions[0] == 1);
    send(renderer, {0xb0, 74, 127});
    REQUIRE(renderer.renderBlock(output, 128));
    auto status = renderer.stats();
    CHECK(status.parameterValues[0] == 8000);
    CHECK(status.parameterRevisions[0] == 1);
    CHECK(status.guiParameterValues[0] == 2400);

    // The value is identical to the old GUI request, but its token is new.
    REQUIRE(renderer.setParameter(LiveParameter::CutoffHz, 2400, 2));
    status = renderer.stats();
    CHECK(status.guiParameterValues[0] == 2400);
    CHECK(status.parameterRevisions[0] == 1);
    REQUIRE(renderer.renderBlock({}, 0));
    CHECK(renderer.stats().parameterRevisions[0] == 1);
    send(renderer, {0xb0, 74, 0});
    REQUIRE(renderer.renderBlock(output, 128));
    status = renderer.stats();
    CHECK(status.parameterRevisions[0] == 2);
    CHECK(status.parameterValues[0] == 80); // New command consumed; MIDI then won.

    REQUIRE(renderer.setParameter(LiveParameter::CutoffHz, 2400, 3));
    REQUIRE(renderer.renderBlock(output, 128));
    status = renderer.stats();
    CHECK(status.parameterRevisions[0] == 3);
    CHECK(status.parameterValues[0] == 2400);
}

TEST_CASE("live parameter coalescing publishes only the final consumed token and value") {
    LiveMidiRenderer renderer(48000, 128, 1, -18, {}, LiveInstrument::Poly);
    std::array<float, 256> output{};
    REQUIRE(renderer.setParameter(LiveParameter::CutoffHz, 1000, 41));
    REQUIRE(renderer.setParameter(LiveParameter::CutoffHz, 2000, 42));
    REQUIRE(renderer.setParameter(LiveParameter::CutoffHz, 3000, 43));
    CHECK(renderer.stats().parameterRevisions[0] == 0);
    REQUIRE(renderer.renderBlock(output, 128));
    const auto status = renderer.stats();
    CHECK(status.parameterValues[0] == 3000);
    CHECK(status.guiParameterValues[0] == 3000);
    CHECK(status.parameterRevisions[0] == 43);
    CHECK_FALSE(renderer.setParameter(LiveParameter::CutoffHz, -1, 44));
    REQUIRE(renderer.renderBlock(output, 128));
    CHECK(renderer.stats().parameterRevisions[0] == 43);
}

TEST_CASE("live parameter tokens and target values remain paired during concurrent capture") {
    AudioHistory history(48000, 0.01, 0.002);
    LiveMidiRenderer renderer(48000, 64, 1, -18, {}, LiveInstrument::Poly, &history);
    std::barrier rendezvous(3);
    std::atomic<bool> controlsDone{false}, audioDone{false}, writerOk{true}, healthy{true};
    constexpr uint32_t lastRevision = 15000;
    std::thread controls([&] {
        rendezvous.arrive_and_wait();
        for (uint32_t revision = 1; revision <= lastRevision; ++revision) {
            const float target = static_cast<float>(100 + revision % 7000);
            if (!renderer.setParameter(LiveParameter::CutoffHz, target, revision)) writerOk.store(false);
            if (revision % 32 == 0) std::this_thread::yield();
        }
        controlsDone.store(true);
    });
    std::thread audio([&] {
        rendezvous.arrive_and_wait();
        std::array<float, 128> output{};
        uint64_t callbacks = 0;
        do {
            if (!renderer.renderBlock(output, 64)) healthy.store(false);
            ++callbacks;
        } while (!controlsDone.load() || callbacks < 256);
        // The final request may arrive after this block's parameter exchange.
        if (!renderer.renderBlock(output, 64)) healthy.store(false);
        audioDone.store(true);
    });
    rendezvous.arrive_and_wait();
    bool coherent = true;
    uint32_t previous = 0;
    uint64_t snapshots = 0;
    do {
        const auto status = renderer.stats();
        const auto revision = status.parameterRevisions[0];
        coherent = coherent && revision >= previous && revision <= lastRevision;
        if (revision != 0)
            coherent = coherent && status.parameterValues[0] == static_cast<float>(100 + revision % 7000);
        previous = revision;
        try {
            const auto captured = history.snapshot();
            coherent = coherent && captured.endFrame % 64 == 0 &&
                       captured.endFrame >= captured.startFrame &&
                       captured.interleaved.size() == (captured.endFrame - captured.startFrame) * 2 &&
                       std::all_of(captured.interleaved.begin(), captured.interleaved.end(),
                                   [](float value) { return value == 0; });
            ++snapshots;
        } catch (const AudioHistoryBusy&) {
            // A fast producer may overwrite all three bounded read attempts.
        }
    } while (!audioDone.load());
    controls.join();
    audio.join();
    CHECK(writerOk.load());
    CHECK(healthy.load());
    CHECK(coherent);
    CHECK(snapshots > 0);
    CHECK(renderer.stats().parameterRevisions[0] == lastRevision);
    CHECK(renderer.stats().parameterValues[0] == 1100);
    CHECK_FALSE(history.captureFaulted());
}
