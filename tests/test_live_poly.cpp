#include "live/LiveMidiRenderer.hpp"
#include <doctest/doctest.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <stdexcept>
#include <thread>

namespace {
using mam::live::LiveInstrument;
using mam::live::LiveMidiRenderer;
using mam::live::LiveParameter;
using Block = std::array<float, 512>;

void send(LiveMidiRenderer& renderer, std::initializer_list<uint8_t> bytes) {
    renderer.receive(std::span<const uint8_t>(bytes.begin(), bytes.size()), 0);
}

void render(LiveMidiRenderer& renderer, Block& block, size_t count = 1) {
    for (size_t index = 0; index < count; ++index) REQUIRE(renderer.renderBlock(block, 256));
}

bool silent(const Block& block) {
    return std::all_of(block.begin(), block.end(), [](float value) { return value == 0; });
}
}

TEST_CASE("live instrument catalog rejects fractional waveforms and incompatible acid controls") {
    LiveMidiRenderer acid(48000, 256, 1, -18);
    LiveMidiRenderer poly(48000, 256, 1, -18, {}, LiveInstrument::Poly);
    CHECK(acid.stats().instrument == LiveInstrument::Acid);
    CHECK(poly.stats().instrument == LiveInstrument::Poly);
    CHECK_THROWS_AS(LiveMidiRenderer(48000, 256, 1, -18, {}, static_cast<LiveInstrument>(2)), std::invalid_argument);
    CHECK(acid.setParameter(LiveParameter::Waveform, 1));
    CHECK_FALSE(acid.setParameter(LiveParameter::Waveform, 2));
    CHECK(poly.setParameter(LiveParameter::Waveform, 3));
    CHECK_FALSE(poly.setParameter(LiveParameter::Waveform, 0.5f));
    CHECK_FALSE(poly.setParameter(LiveParameter::Waveform, 4));
    for (auto parameter : {LiveParameter::AttackMs, LiveParameter::DecayMs,
                          LiveParameter::Sustain, LiveParameter::ReleaseMs}) {
        CHECK_FALSE(mam::live::parameterSupported(LiveInstrument::Acid, parameter));
        CHECK(mam::live::parameterSupported(LiveInstrument::Poly, parameter));
        CHECK_FALSE(acid.setParameter(parameter, mam::live::parameterInfo(parameter)->defaultValue));
    }
    CHECK_FALSE(poly.setParameter(LiveParameter::AttackMs, 0));
    CHECK_FALSE(poly.setParameter(LiveParameter::Sustain, 1.001f));
    CHECK_FALSE(poly.setParameter(LiveParameter::Drive, std::numeric_limits<float>::infinity()));
    CHECK_FALSE(mam::live::parameterSupported(static_cast<LiveInstrument>(99), LiveParameter::Drive));
    CHECK_FALSE(mam::live::validLiveParameter(LiveInstrument::Poly, static_cast<LiveParameter>(255), 0));
}

TEST_CASE("live poly plays chords and releases every pitch without a background tone") {
    LiveMidiRenderer renderer(48000, 256, 1, -18, {}, LiveInstrument::Poly);
    Block block{};
    render(renderer, block);
    CHECK(silent(block));
    REQUIRE(renderer.setParameter(LiveParameter::ReleaseMs, 5));
    send(renderer, {0x90, 60, 100, 0x90, 64, 110, 0x90, 67, 120});
    render(renderer, block, 8);
    CHECK_FALSE(silent(block));
    CHECK(renderer.stats().heldKeys == 3);
    CHECK(renderer.stats().activeVoices == 3);
    CHECK(renderer.stats().activeNote == 67);
    CHECK(renderer.stats().amplitudeActive);
    // Note-on with velocity zero is a release, including in poly mode.
    send(renderer, {0x80, 60, 0, 0x90, 64, 0, 0x80, 67, 0});
    render(renderer, block, 12);
    CHECK(silent(block));
    CHECK(renderer.stats().heldKeys == 0);
    CHECK(renderer.stats().activeVoices == 0);
    CHECK(renderer.stats().activeNote == -1);
    CHECK_FALSE(renderer.stats().amplitudeActive);
    CHECK(renderer.stats().notesStarted == 3);
    CHECK(renderer.stats().noteOffs == 3);
    CHECK(renderer.stats().faults == 0);
}

TEST_CASE("live poly pedal release and duplicate retriggers leave no stranded voices") {
    LiveMidiRenderer renderer(48000, 256, 1, -18, {}, LiveInstrument::Poly);
    REQUIRE(renderer.setParameter(LiveParameter::ReleaseMs, 5));
    Block block{};
    send(renderer, {0x90, 60, 90, 0x90, 60, 110, 0xb0, 64, 127, 0x80, 60, 0});
    render(renderer, block, 8);
    CHECK(renderer.stats().duplicateNoteOns == 1);
    CHECK(renderer.stats().heldKeys == 0);
    CHECK(renderer.stats().sustainedKeys == 1);
    CHECK(renderer.stats().activeVoices == 1);
    CHECK_FALSE(silent(block));
    send(renderer, {0xb0, 64, 0});
    render(renderer, block, 12);
    CHECK(silent(block));
    CHECK(renderer.stats().sustainedKeys == 0);
    CHECK(renderer.stats().activeVoices == 0);
    CHECK_FALSE(renderer.stats().sustain);
    CHECK(renderer.stats().unmatchedNoteOffs == 0);
}

TEST_CASE("live poly has eight voices and releasing a stolen key cannot release its replacement") {
    LiveMidiRenderer renderer(48000, 256, 1, -6, {}, LiveInstrument::Poly);
    REQUIRE(renderer.setParameter(LiveParameter::ReleaseMs, 5));
    Block block{};
    for (uint8_t pitch = 60; pitch < 69; ++pitch) send(renderer, {0x90, pitch, 127});
    render(renderer, block, 8);
    CHECK(renderer.stats().heldKeys == 9);
    CHECK(renderer.stats().activeVoices == 8);
    CHECK(renderer.stats().stolenVoices == 1);
    CHECK(renderer.stats().activeNote == 68);
    CHECK(std::all_of(block.begin(), block.end(), [](float value) {
        return std::isfinite(value) && std::abs(value) <= 0.502f;
    }));
    send(renderer, {0x80, 60, 0});
    render(renderer, block, 4);
    CHECK(renderer.stats().activeVoices == 8);
    CHECK(renderer.stats().heldKeys == 8);
    CHECK(renderer.stats().stolenVoices == 1);
    send(renderer, {0xb0, 123, 0});
    render(renderer, block, 12);
    CHECK(silent(block));
    CHECK(renderer.stats().heldKeys == 0);
    CHECK(renderer.stats().activeVoices == 0);
}

TEST_CASE("live poly all notes off respects pedal and reset controllers releases it") {
    LiveMidiRenderer renderer(48000, 256, 1, -18, {}, LiveInstrument::Poly);
    REQUIRE(renderer.setParameter(LiveParameter::ReleaseMs, 5));
    Block block{};
    send(renderer, {0x90, 60, 100, 0x90, 67, 100, 0xb0, 64, 127, 0xb0, 123, 0});
    render(renderer, block, 8);
    CHECK(renderer.stats().heldKeys == 0);
    CHECK(renderer.stats().sustainedKeys == 2);
    CHECK(renderer.stats().activeVoices == 2);
    send(renderer, {0xb0, 121, 0});
    render(renderer, block, 12);
    CHECK_FALSE(renderer.stats().sustain);
    CHECK(renderer.stats().sustainedKeys == 0);
    CHECK(renderer.stats().activeVoices == 0);
    CHECK(silent(block));
}

TEST_CASE("live poly panic stop and input overflow silence chords immediately") {
    for (int scenario = 0; scenario < 3; ++scenario) {
        LiveMidiRenderer renderer(48000, 256, 1, -18, {}, LiveInstrument::Poly);
        Block block{};
        send(renderer, {0x90, 60, 127, 0x90, 64, 127, 0x90, 67, 127});
        render(renderer, block, 8);
        REQUIRE_FALSE(silent(block));
        if (scenario == 0) renderer.requestPanic();
        else if (scenario == 1) renderer.requestStop();
        else {
            for (size_t index = 0; index <= mam::hardware::MidiInbox::capacity(); ++index)
                send(renderer, {0x90, 72, 100});
        }
        CHECK(renderer.renderBlock(block, 256) == (scenario != 2));
        CHECK(silent(block));
        CHECK(renderer.stats().activeVoices == 0);
        CHECK(renderer.stats().heldKeys == 0);
        CHECK_FALSE(renderer.stats().amplitudeActive);
        if (scenario == 0) {
            send(renderer, {0x90, 72, 100});
            render(renderer, block, 8);
            CHECK_FALSE(silent(block));
            CHECK(renderer.stats().activeVoices == 1);
        }
    }
}

TEST_CASE("live poly parameters publish actual targets and mapped MIDI wins the block") {
    LiveMidiRenderer renderer(48000, 256, 2, -24, {10, 11, 12}, LiveInstrument::Poly);
    Block block{};
    REQUIRE(renderer.setParameter(LiveParameter::Waveform, 3));
    REQUIRE(renderer.setParameter(LiveParameter::AttackMs, 21));
    REQUIRE(renderer.setParameter(LiveParameter::ReleaseMs, 88));
    REQUIRE(renderer.setParameter(LiveParameter::CutoffHz, 2000));
    REQUIRE(renderer.setParameter(LiveParameter::TuneSemitones, -12));
    REQUIRE(renderer.renderBlock({}, 0));
    CHECK(renderer.stats().parameterValues[4] == 0);
    send(renderer, {0xb1, 10, 127, 0x90, 60, 100, 0x91, 67, 100});
    render(renderer, block);
    const auto stats = renderer.stats();
    CHECK(stats.parameterValues[4] == 3);
    CHECK(stats.parameterValues[5] == 21);
    CHECK(stats.parameterValues[8] == 88);
    CHECK(stats.parameterValues[11] == -12);
    CHECK(stats.parameterValues[0] == 8000);
    CHECK(stats.cutoffHz == 8000);
    CHECK(stats.gainDb == -24);
    CHECK(stats.notesStarted == 1);
    CHECK(stats.ignoredMessages == 1);
    CHECK(stats.activeNote == 67);
}

TEST_CASE("live acid richer controls retain sound when idle and change an active timbre") {
    LiveMidiRenderer original(48000, 256, 1, -18), changed(48000, 256, 1, -18);
    Block a{}, b{};
    send(original, {0x90, 60, 100});
    send(changed, {0x90, 60, 100});
    render(original, a, 8); render(changed, b, 8);
    REQUIRE(a == b);
    REQUIRE(changed.setParameter(LiveParameter::Waveform, 1));
    REQUIRE(changed.setParameter(LiveParameter::Drive, 0.7f));
    REQUIRE(changed.setParameter(LiveParameter::TuneSemitones, 7));
    REQUIRE(changed.setParameter(LiveParameter::GlideMs, 80));
    render(original, a, 24); render(changed, b, 24);
    CHECK(a != b);
    CHECK(std::all_of(b.begin(), b.end(), [](float value) { return std::isfinite(value); }));
    CHECK(changed.stats().notesStarted == 1); // Controls did not retrigger the gate.
    CHECK(changed.stats().parameterValues[4] == 1);
    CHECK(changed.stats().parameterValues[9] == 80);
    CHECK(changed.stats().parameterValues[10] == 0.7f);
    CHECK(changed.stats().parameterValues[11] == 7);
    send(changed, {0x80, 60, 0});
    render(changed, b, 12);
    CHECK(silent(b));
    CHECK(changed.stats().activeVoices == 0);
}

TEST_CASE("live poly controls and coherent voice snapshots tolerate concurrent observation") {
    LiveMidiRenderer renderer(48000, 256, 1, -18, {}, LiveInstrument::Poly);
    std::atomic<bool> start{false}, done{false}, valid{true};
    std::thread controls([&] {
        while (!start.load(std::memory_order_acquire)) std::this_thread::yield();
        for (unsigned index = 0; index < 4000; ++index) {
            if (!renderer.setParameter(LiveParameter::Waveform, static_cast<float>(index % 4)) ||
                !renderer.setParameter(LiveParameter::AttackMs, 1.0f + static_cast<float>(index % 1000)) ||
                !renderer.setParameter(LiveParameter::Drive, static_cast<float>(index % 101) / 100)) valid.store(false);
            const auto stats = renderer.stats();
            if (stats.activeVoices > 8 || stats.heldKeys > 128 || stats.activeNote < -1 || stats.activeNote > 127)
                valid.store(false);
        }
        done.store(true, std::memory_order_release);
    });
    Block block{};
    start.store(true, std::memory_order_release);
    bool rendered = true;
    for (uint8_t pitch = 50; pitch < 70; ++pitch) {
        send(renderer, {0x90, pitch, 100});
        rendered = renderer.renderBlock(block, 256) && rendered;
    }
    while (!done.load(std::memory_order_acquire)) rendered = renderer.renderBlock(block, 256) && rendered;
    controls.join();
    CHECK(rendered);
    CHECK(valid.load());
    CHECK(renderer.stats().activeVoices == 8);
    CHECK(renderer.stats().faults == 0);
    renderer.requestPanic();
    render(renderer, block);
    CHECK(silent(block));
}
