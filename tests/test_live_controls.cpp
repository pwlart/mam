#include "live/LiveMidiRenderer.hpp"
#include <doctest/doctest.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <limits>
#include <thread>

namespace {
using mam::live::LiveMidiRenderer;
using mam::live::LiveParameter;
using StereoBlock = std::array<float, 1024>;

void note(LiveMidiRenderer& renderer, uint8_t status = 0x90, uint8_t pitch = 60) {
    const std::array<uint8_t, 3> message{status, pitch, 100};
    renderer.receive(message, 0);
}

bool silence(const StereoBlock& block) {
    return std::all_of(block.begin(), block.end(), [](float sample) { return sample == 0; });
}

float maximum(const StereoBlock& block) {
    float result = 0;
    for (float sample : block) result = std::max(result, std::abs(sample));
    return result;
}
}

TEST_CASE("live console parameter metadata and bounds are authoritative") {
    LiveMidiRenderer renderer(48000, 512, 1, -18);
    for (const auto& parameter : mam::live::liveParameters) {
        CHECK(mam::live::parameterInfo(parameter.id) == &parameter);
        for (float value : {parameter.minimum, parameter.maximum, parameter.defaultValue})
            CHECK(renderer.setParameter(parameter.id, value) ==
                mam::live::validLiveParameter(mam::live::LiveInstrument::Acid, parameter.id, value));
        CHECK_FALSE(renderer.setParameter(parameter.id, std::nextafter(parameter.minimum, -INFINITY)));
        CHECK_FALSE(renderer.setParameter(parameter.id, std::nextafter(parameter.maximum, INFINITY)));
        CHECK_FALSE(renderer.setParameter(parameter.id, std::numeric_limits<float>::quiet_NaN()));
        CHECK_FALSE(renderer.setParameter(parameter.id, std::numeric_limits<float>::infinity()));
    }
    CHECK_FALSE(renderer.setParameter(static_cast<LiveParameter>(255), 0));
    CHECK(mam::live::parameterInfo(static_cast<LiveParameter>(255)) == nullptr);
    StereoBlock block{};
    REQUIRE(renderer.renderBlock(block, 512));
    CHECK(renderer.stats().cutoffHz == 800);
    CHECK(renderer.stats().resonance == 0.3f);
    CHECK(renderer.stats().envelopeMod == 0.5f);
    CHECK(renderer.stats().gainDb == -18);
    renderer.requestStop();
    CHECK_FALSE(renderer.setParameter(LiveParameter::CutoffHz, 1000));
}

TEST_CASE("live console coalesces parameters at nonzero boundaries with explicit MIDI precedence") {
    LiveMidiRenderer renderer(48000, 512, 1, -24);
    StereoBlock block{};
    REQUIRE(renderer.setParameter(LiveParameter::CutoffHz, 2000));
    REQUIRE(renderer.setParameter(LiveParameter::CutoffHz, 3000));
    REQUIRE(renderer.setParameter(LiveParameter::Resonance, 0.4f));
    REQUIRE(renderer.setParameter(LiveParameter::EnvelopeMod, 0.9f));
    REQUIRE(renderer.setParameter(LiveParameter::GainDb, -30));
    REQUIRE(renderer.renderBlock({}, 0));
    CHECK(renderer.stats().cutoffHz == 800);
    CHECK(renderer.stats().gainDb == -24);
    REQUIRE(renderer.renderBlock(block, 512));
    CHECK(renderer.stats().cutoffHz == 3000);
    CHECK(renderer.stats().resonance == 0.4f);
    CHECK(renderer.stats().envelopeMod == 0.9f);
    CHECK(renderer.stats().gainDb == -30);
    REQUIRE(renderer.setParameter(LiveParameter::CutoffHz, 1000));
    const std::array<uint8_t, 3> cutoff{0xb0, 74, 127};
    renderer.receive(cutoff, 0);
    REQUIRE(renderer.renderBlock(block, 512));
    CHECK(renderer.stats().cutoffHz == 8000);
    REQUIRE(renderer.renderBlock(block, 512));
    CHECK(renderer.stats().cutoffHz == 8000); // No stale GUI request reapplied.
}

TEST_CASE("live console default requests retain exact generated PCM") {
    LiveMidiRenderer untouched(44100, 512, 1, -18), defaults(44100, 512, 1, -18);
    for (const auto& parameter : mam::live::liveParameters) {
        if (mam::live::parameterSupported(mam::live::LiveInstrument::Acid, parameter.id))
            REQUIRE(defaults.setParameter(parameter.id, parameter.defaultValue));
    }
    note(untouched); note(defaults);
    StereoBlock a{}, b{};
    for (size_t index = 0; index < 30; ++index) {
        REQUIRE(untouched.renderBlock(a, 512));
        REQUIRE(defaults.renderBlock(b, 512));
        CHECK(a == b);
    }
}

TEST_CASE("live console gain changes are smoothed while filter commands change the voice") {
    LiveMidiRenderer reference(48000, 512, 1, -18), changed(48000, 512, 1, -18);
    note(reference); note(changed);
    StereoBlock a{}, b{};
    for (size_t index = 0; index < 20; ++index) {
        REQUIRE(reference.renderBlock(a, 512));
        REQUIRE(changed.renderBlock(b, 512));
        REQUIRE(a == b);
    }
    REQUIRE(changed.setParameter(LiveParameter::GainDb, -60));
    REQUIRE(reference.renderBlock(a, 512));
    REQUIRE(changed.renderBlock(b, 512));
    // A direct gain step would be roughly 0.008 of the original at every frame.
    CHECK(maximum(b) > maximum(a) * 0.05f);
    for (size_t index = 0; index < 80; ++index) {
        REQUIRE(reference.renderBlock(a, 512));
        REQUIRE(changed.renderBlock(b, 512));
    }
    CHECK(maximum(b) == doctest::Approx(maximum(a) * std::pow(10.0f, -42.0f / 20)).epsilon(0.001));
    REQUIRE(changed.setParameter(LiveParameter::GainDb, -18));
    REQUIRE(changed.setParameter(LiveParameter::CutoffHz, 4000));
    REQUIRE(changed.setParameter(LiveParameter::Resonance, 0.55f));
    REQUIRE(changed.setParameter(LiveParameter::EnvelopeMod, 0.05f));
    for (size_t index = 0; index < 80; ++index) {
        REQUIRE(reference.renderBlock(a, 512));
        REQUIRE(changed.renderBlock(b, 512));
    }
    CHECK(a != b);
    CHECK(std::all_of(b.begin(), b.end(), [](float x) { return std::isfinite(x) && std::abs(x) <= 0.126f; }));
}

TEST_CASE("live console panic drains admitted backlog and permits fresh notes") {
    LiveMidiRenderer renderer(48000, 512, 1, -18);
    StereoBlock block{};
    note(renderer);
    REQUIRE(renderer.renderBlock(block, 512));
    REQUIRE_FALSE(silence(block));
    // More than the normal 256-message block budget, without overflowing.
    for (size_t index = 0; index < 700; ++index) note(renderer);
    renderer.requestPanic();
    renderer.requestPanic(); // Intentional coalescing of identical safety requests.
    REQUIRE(renderer.renderBlock({}, 0));
    CHECK(renderer.stats().panics == 0);
    REQUIRE(renderer.renderBlock(block, 512));
    CHECK(silence(block));
    CHECK(renderer.stats().panics == 1);
    CHECK(renderer.stats().panicDiscardedMessages == 700);
    CHECK(renderer.stats().heldKeys == 0);
    CHECK(renderer.stats().activeNote == -1);
    REQUIRE(renderer.renderBlock(block, 512));
    CHECK(silence(block));
    note(renderer, 0x90, 67);
    REQUIRE(renderer.renderBlock(block, 512));
    CHECK_FALSE(silence(block));
    CHECK(renderer.stats().activeNote == 67);
    CHECK(renderer.stats().faults == 0);
}

TEST_CASE("live console meters follow completed output and clear on silence stop and faults") {
    LiveMidiRenderer renderer(48000, 512, 1, -18);
    StereoBlock block{};
    note(renderer);
    REQUIRE(renderer.renderBlock(block, 512));
    CHECK(renderer.stats().meterLeft == maximum(block));
    CHECK(renderer.stats().meterRight == maximum(block));
    const float peak = renderer.stats().peak;
    note(renderer, 0x80);
    for (size_t index = 0; index < 10; ++index) REQUIRE(renderer.renderBlock(block, 512));
    CHECK(renderer.stats().meterLeft == 0);
    CHECK(renderer.stats().meterRight == 0);
    CHECK(renderer.stats().peak >= peak);
    note(renderer);
    REQUIRE(renderer.renderBlock(block, 512));
    REQUIRE(renderer.stats().meterLeft > 0);
    renderer.requestStop();
    REQUIRE(renderer.renderBlock(block, 512));
    CHECK(renderer.stats().meterLeft == 0);
    CHECK(silence(block));

    LiveMidiRenderer faulty(48000, 512, 1, -18);
    note(faulty);
    REQUIRE(faulty.renderBlock(block, 512));
    REQUIRE_FALSE(faulty.renderBlock(block, 513));
    CHECK(faulty.stats().meterLeft == 0);
    CHECK(silence(block));
}

TEST_CASE("live console control requests and MIDI remain independent under concurrent delivery") {
    LiveMidiRenderer renderer(48000, 512, 1, -18);
    std::atomic<unsigned> request{0}, acknowledged{0};
    std::atomic<bool> controlDone{false};
    std::atomic<bool> controlsAccepted{true};
    std::thread midi([&] {
        for (unsigned index = 1; index <= 100; ++index) {
            while (request.load(std::memory_order_acquire) < index) std::this_thread::yield();
            note(renderer, index % 2 ? 0x90 : 0x80);
            acknowledged.store(index, std::memory_order_release);
        }
    });
    std::thread controls([&] {
        for (unsigned index = 0; index < 20000; ++index) {
            const float ratio = static_cast<float>(index % 101) / 100;
            if (!renderer.setParameter(LiveParameter::CutoffHz, 80 + 7920 * ratio) ||
                !renderer.setParameter(LiveParameter::Resonance, 0.6f * ratio) ||
                !renderer.setParameter(LiveParameter::EnvelopeMod, ratio) ||
                !renderer.setParameter(LiveParameter::GainDb, -60 + 42 * ratio))
                controlsAccepted.store(false);
        }
        controlDone.store(true, std::memory_order_release);
    });
    StereoBlock block{};
    bool rendered = true;
    for (unsigned index = 1; index <= 100; ++index) {
        request.store(index, std::memory_order_release);
        while (acknowledged.load(std::memory_order_acquire) < index) std::this_thread::yield();
        rendered = renderer.renderBlock(block, 512) && rendered;
    }
    while (!controlDone.load(std::memory_order_acquire))
        rendered = renderer.renderBlock(block, 512) && rendered;
    midi.join(); controls.join();
    REQUIRE(rendered);
    CHECK(controlsAccepted.load());
    CHECK(renderer.stats().messages == 100);
    CHECK(renderer.stats().droppedMessages == 0);
    CHECK(renderer.stats().droppedInputChunks == 0);
    CHECK(renderer.stats().faults == 0);
    CHECK(renderer.stats().heldKeys == 0);
    CHECK(std::all_of(block.begin(), block.end(), [](float sample) { return std::isfinite(sample); }));
}
