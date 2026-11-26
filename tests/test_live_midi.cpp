#include "live/LiveMidiRenderer.hpp"
#include <doctest/doctest.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {
using mam::live::LiveMidiRenderer;
using mam::live::LiveMidiControlMap;
void send(LiveMidiRenderer& renderer, std::initializer_list<uint8_t> bytes, uint64_t time = 0) {
    renderer.receive(std::span<const uint8_t>(bytes.begin(), bytes.size()), time);
}
std::vector<float> render(LiveMidiRenderer& renderer, uint32_t frames) {
    std::vector<float> result;
    result.reserve(frames);
    std::array<float, 1024> block{};
    while (frames) {
        const uint32_t count = std::min(frames, 512u);
        REQUIRE(renderer.renderBlock(std::span(block).first(count * 2), count));
        for (uint32_t index = 0; index < count; ++index) {
            CHECK(block[index * 2] == block[index * 2 + 1]);
            result.push_back(block[index * 2]);
        }
        frames -= count;
    }
    return result;
}
bool silent(const std::vector<float>& samples) {
    return std::all_of(samples.begin(), samples.end(), [](float x) { return x == 0; });
}
double power(const std::vector<float>& samples) {
    double sum = 0;
    for (float sample : samples) sum += static_cast<double>(sample) * sample;
    return sum / static_cast<double>(samples.size());
}
double frequency(LiveMidiRenderer& renderer) {
    render(renderer, 4800); // Let pitch glide settle before measuring periods.
    const auto samples = render(renderer, 24000);
    size_t crossings = 0;
    for (size_t i = 1; i < samples.size(); ++i)
        if (samples[i - 1] <= 0 && samples[i] > 0) ++crossings;
    return static_cast<double>(crossings) * 2.0;
}
}

TEST_CASE("live MIDI validates configuration before callbacks") {
    CHECK_THROWS_AS(LiveMidiRenderer(0, 512, 1, -18), std::invalid_argument);
    CHECK_THROWS_AS(LiveMidiRenderer(std::numeric_limits<double>::quiet_NaN(), 512, 1, -18), std::invalid_argument);
    CHECK_THROWS_AS(LiveMidiRenderer(48000, 0, 1, -18), std::invalid_argument);
    CHECK_THROWS_AS(LiveMidiRenderer(48000, 65537, 1, -18), std::invalid_argument);
    CHECK_THROWS_AS(LiveMidiRenderer(48000, 512, 0, -18), std::invalid_argument);
    CHECK_THROWS_AS(LiveMidiRenderer(48000, 512, 17, -18), std::invalid_argument);
    CHECK_THROWS_AS(LiveMidiRenderer(48000, 512, 1, 0), std::invalid_argument);
    CHECK_THROWS_AS(LiveMidiRenderer(48000, 512, 1, -61), std::invalid_argument);
    CHECK_THROWS_AS(LiveMidiRenderer(48000, 512, 1, std::numeric_limits<float>::infinity()), std::invalid_argument);
}

TEST_CASE("live MIDI starts silent and releases notes including zero velocity note on") {
    LiveMidiRenderer renderer(48000, 512, 1, -18);
    CHECK(silent(render(renderer, 512)));
    send(renderer, {0x90, 60, 100});
    CHECK(power(render(renderer, 4800)) > 1e-6);
    send(renderer, {0x80, 60, 64});
    render(renderer, 2400);
    CHECK(silent(render(renderer, 512)));
    send(renderer, {0x90, 60, 100});
    CHECK(power(render(renderer, 1024)) > 1e-6);
    send(renderer, {0x90, 60, 0});
    render(renderer, 2400);
    CHECK(silent(render(renderer, 512)));
    CHECK(renderer.stats().notesStarted == 2);
    CHECK(renderer.stats().messages == 4);
    CHECK(renderer.stats().faults == 0);
}

TEST_CASE("live MIDI velocity changes level under the conservative gain ceiling") {
    LiveMidiRenderer soft(48000, 512, 1, -18), firm(48000, 512, 1, -18);
    send(soft, {0x90, 60, 20}); send(firm, {0x90, 60, 127});
    const auto softOutput = render(soft, 4800), firmOutput = render(firm, 4800);
    CHECK(power(firmOutput) > power(softOutput) * 4);
    const float limit = std::pow(10.0f, -18.0f / 20.0f);
    CHECK(std::all_of(firmOutput.begin(), firmOutput.end(), [=](float x) { return std::isfinite(x) && std::abs(x) <= limit; }));
    CHECK(firm.stats().peak <= limit);
    CHECK(firm.stats().peak > soft.stats().peak);
}

TEST_CASE("live MIDI selects one channel and counts unsupported controls") {
    LiveMidiRenderer renderer(48000, 512, 2, -18);
    send(renderer, {0x90, 60, 100, 0xb0, 64, 127, 0xd1, 30, 0xc1, 2, 0xb1, 21, 100, 0xf8});
    CHECK(silent(render(renderer, 512)));
    CHECK(renderer.stats().ignoredMessages == 6);
    send(renderer, {0x91, 60, 100});
    CHECK(power(render(renderer, 1024)) > 1e-6);
    send(renderer, {0x81, 60, 0});
    render(renderer, 2400);
    CHECK(silent(render(renderer, 512)));
}

TEST_CASE("live MIDI last note priority returns to an earlier held note") {
    LiveMidiRenderer renderer(48000, 512, 1, -18);
    send(renderer, {0x90, 60, 100, 0x90, 67, 100});
    CHECK(frequency(renderer) == doctest::Approx(392).epsilon(0.02));
    send(renderer, {0x80, 67, 0});
    CHECK(frequency(renderer) == doctest::Approx(261.626).epsilon(0.02));
    send(renderer, {0x80, 60, 0});
    render(renderer, 2400);
    CHECK(silent(render(renderer, 512)));
}

TEST_CASE("live MIDI noncurrent release leaves the current pitch playing") {
    LiveMidiRenderer renderer(48000, 512, 1, -18);
    send(renderer, {0x90, 60, 100, 0x90, 67, 100, 0x80, 60, 0});
    CHECK(frequency(renderer) == doctest::Approx(392).epsilon(0.02));
    send(renderer, {0x80, 67, 0}); render(renderer, 2400);
    CHECK(silent(render(renderer, 512)));
}

TEST_CASE("live MIDI duplicate note ons release with one key release") {
    LiveMidiRenderer renderer(48000, 512, 1, -18);
    bool zeroVelocity = false;
    SUBCASE("ordinary note off") {}
    SUBCASE("zero velocity note on") { zeroVelocity = true; }

    CHECK(silent(render(renderer, 512)));
    send(renderer, {0x90, 60, 80});
    CHECK(power(render(renderer, 1024)) > 1e-6);
    send(renderer, {0x90, 60, 100});
    CHECK(power(render(renderer, 4800)) > 1e-6);
    if (zeroVelocity) send(renderer, {0x90, 60, 0});
    else send(renderer, {0x80, 60, 0});
    render(renderer, 2400);
    CHECK(silent(render(renderer, 512)));
    CHECK(renderer.stats().notesStarted == 2);

    // An extra release is harmless; it cannot be needed to stop a retrigger.
    send(renderer, {0x80, 60, 0});
    CHECK(silent(render(renderer, 512)));
    CHECK(renderer.stats().ignoredMessages == 1);
}

TEST_CASE("live MIDI duplicate note release returns to the earlier held key") {
    LiveMidiRenderer renderer(48000, 512, 1, -18);
    CHECK(silent(render(renderer, 512)));
    send(renderer, {0x90, 60, 100, 0x90, 67, 80, 0x90, 67, 100});
    CHECK(frequency(renderer) == doctest::Approx(392).epsilon(0.02));
    send(renderer, {0x80, 67, 0});
    CHECK(frequency(renderer) == doctest::Approx(261.626).epsilon(0.02));
    send(renderer, {0x80, 60, 0}); render(renderer, 2400);
    CHECK(silent(render(renderer, 512)));
}

TEST_CASE("live MIDI duplicate notes obey sustain and return to held priority") {
    LiveMidiRenderer renderer(48000, 512, 1, -18);
    CHECK(silent(render(renderer, 512)));
    send(renderer, {0x90, 60, 100, 0xb0, 64, 127,
                    0x90, 67, 80, 0x90, 67, 100, 0x80, 67, 0});
    CHECK(frequency(renderer) == doctest::Approx(392).epsilon(0.02));
    send(renderer, {0xb0, 64, 0});
    CHECK(frequency(renderer) == doctest::Approx(261.626).epsilon(0.02));

    // The duplicated remaining key is retained only until the pedal comes up.
    send(renderer, {0xb0, 64, 127, 0x90, 60, 80, 0x90, 60, 0});
    CHECK(power(render(renderer, 4800)) > 1e-6);
    send(renderer, {0xb0, 64, 0}); render(renderer, 2400);
    CHECK(silent(render(renderer, 512)));
}

TEST_CASE("live MIDI telemetry distinguishes held sustained releasing and silent states") {
    LiveMidiRenderer renderer(48000, 512, 1, -18);
    auto state = renderer.stats();
    CHECK(state.heldKeys == 0);
    CHECK(state.sustainedKeys == 0);
    CHECK(state.activeNote == -1);
    CHECK_FALSE(state.sustain);
    CHECK_FALSE(state.amplitudeActive);
    CHECK(state.duplicateNoteOns == 0);
    CHECK(state.noteOffs == 0);
    CHECK(state.unmatchedNoteOffs == 0);

    send(renderer, {0x90, 60, 100}); render(renderer, 1024);
    send(renderer, {0x90, 60, 80, 0xb0, 64, 127}); render(renderer, 1);
    state = renderer.stats();
    CHECK(state.heldKeys == 1);
    CHECK(state.sustainedKeys == 0);
    CHECK(state.activeNote == 60);
    CHECK(state.sustain);
    CHECK(state.amplitudeActive);
    CHECK(state.duplicateNoteOns == 1);

    send(renderer, {0x80, 60, 0}); render(renderer, 1);
    state = renderer.stats();
    CHECK(state.heldKeys == 0);
    CHECK(state.sustainedKeys == 1);
    CHECK(state.activeNote == 60);
    CHECK(state.sustain);
    CHECK(state.amplitudeActive);
    CHECK(state.noteOffs == 1);
    CHECK(state.unmatchedNoteOffs == 0);

    send(renderer, {0x90, 60, 0}); render(renderer, 1);
    state = renderer.stats();
    CHECK(state.noteOffs == 2);
    CHECK(state.unmatchedNoteOffs == 1);
    CHECK(state.sustainedKeys == 1);
    CHECK(state.activeNote == 60);

    send(renderer, {0xb0, 64, 0}); render(renderer, 1);
    state = renderer.stats();
    CHECK(state.heldKeys == 0);
    CHECK(state.sustainedKeys == 0);
    CHECK(state.activeNote == -1);
    CHECK_FALSE(state.sustain);
    CHECK(state.amplitudeActive); // The release tail is distinct from a held note.
    render(renderer, 2400);
    state = renderer.stats();
    CHECK_FALSE(state.amplitudeActive);
    CHECK(silent(render(renderer, 512)));

    send(renderer, {0x90, 67, 100, 0xb0, 64, 127, 0x80, 67, 0});
    CHECK(power(render(renderer, 1024)) > 1e-6);
    send(renderer, {0xb0, 120, 0});
    CHECK(silent(render(renderer, 1)));
    state = renderer.stats();
    CHECK(state.heldKeys == 0);
    CHECK(state.sustainedKeys == 0);
    CHECK(state.activeNote == -1);
    CHECK_FALSE(state.sustain);
    CHECK_FALSE(state.amplitudeActive);
    CHECK(state.panics == 1);
    CHECK(state.duplicateNoteOns == 1);
    CHECK(state.noteOffs == 3);
    CHECK(state.unmatchedNoteOffs == 1);
}

TEST_CASE("live MIDI sustain retains released keys and pedal up restores held priority") {
    LiveMidiRenderer renderer(48000, 512, 1, -18);
    send(renderer, {0x90, 60, 100, 0xb0, 64, 127, 0x90, 67, 100, 0x80, 67, 0});
    CHECK(frequency(renderer) == doctest::Approx(392).epsilon(0.02));
    send(renderer, {0xb0, 64, 0});
    CHECK(frequency(renderer) == doctest::Approx(261.626).epsilon(0.02));
    send(renderer, {0xb0, 64, 127, 0x80, 60, 0});
    CHECK(power(render(renderer, 4800)) > 1e-6);
    send(renderer, {0xb0, 64, 0}); render(renderer, 2400);
    CHECK(silent(render(renderer, 512)));
}

TEST_CASE("live MIDI all notes off respects sustain and all sound off panics immediately") {
    LiveMidiRenderer renderer(48000, 512, 1, -18);
    send(renderer, {0x90, 60, 100, 0xb0, 64, 127, 0xb0, 123, 0});
    CHECK(power(render(renderer, 4800)) > 1e-6);
    send(renderer, {0xb0, 64, 0}); render(renderer, 2400);
    CHECK(silent(render(renderer, 512)));
    send(renderer, {0x90, 60, 100}); render(renderer, 1024);
    send(renderer, {0xb0, 120, 0});
    CHECK(silent(render(renderer, 1)));
    CHECK(renderer.stats().panics == 1);
    CHECK_FALSE(renderer.stats().stopped);
    send(renderer, {0x90, 60, 100});
    CHECK(power(render(renderer, 1024)) > 1e-6);
    send(renderer, {0xff});
    CHECK(silent(render(renderer, 1)));
    CHECK(renderer.stats().panics == 2);
}

TEST_CASE("live MIDI reset controllers releases sustain and recentres held pitch") {
    LiveMidiRenderer renderer(48000, 512, 1, -18);
    send(renderer, {0x90, 69, 100, 0xe0, 127, 127});
    CHECK(frequency(renderer) == doctest::Approx(493.883).epsilon(0.02));
    send(renderer, {0xb0, 121, 0});
    CHECK(frequency(renderer) == doctest::Approx(440).epsilon(0.02));
    send(renderer, {0xb0, 64, 127, 0x80, 69, 0}); render(renderer, 4800);
    send(renderer, {0xb0, 121, 0}); render(renderer, 2400);
    CHECK(silent(render(renderer, 512)));
}

TEST_CASE("live MIDI pitch bend covers both endpoints without a note retrigger") {
    LiveMidiRenderer renderer(48000, 512, 1, -18);
    send(renderer, {0x90, 69, 100, 0xe0, 0, 0});
    CHECK(frequency(renderer) == doctest::Approx(391.995).epsilon(0.02));
    send(renderer, {0xe0, 127, 127});
    CHECK(frequency(renderer) == doctest::Approx(493.883).epsilon(0.02));
    send(renderer, {0xe0, 0, 64});
    CHECK(frequency(renderer) == doctest::Approx(440).epsilon(0.02));
    CHECK(renderer.stats().notesStarted == 1);
}

TEST_CASE("TB303 additive retune does not restart the legacy envelope") {
    Tb303ExtSynth reference(Tb303ExtParams{}, 48000), retuned(Tb303ExtParams{}, 48000);
    reference.noteOn(60, 0.8f, 0); retuned.noteOn(60, 0.8f, 0);
    for (int i = 0; i < 2000; ++i) CHECK(reference.process() == retuned.process());
    retuned.setPitch(60);
    for (int i = 0; i < 2000; ++i) CHECK(reference.process() == retuned.process());
}

TEST_CASE("live MIDI controllers and rates stay finite and inside the gain ceiling") {
    for (const double rate : {8000.0, 44100.0, 48000.0, 96000.0, 192000.0}) {
        LiveMidiRenderer renderer(rate, 512, 1, -6);
        send(renderer, {0x90, 69, 127, 0xb0, 1, 127, 0xb0, 74, 127, 0xb0, 71, 127});
        const auto output = render(renderer, 4096);
        const float bound = std::pow(10.0f, -6.0f / 20.0f);
        CHECK(std::all_of(output.begin(), output.end(), [=](float x) { return std::isfinite(x) && std::abs(x) <= bound; }));
        CHECK(renderer.stats().faults == 0);
        CHECK(renderer.stats().ignoredMessages == 0);
    }
}

TEST_CASE("live MIDI control maps reject reserved or duplicate routes before rendering") {
    CHECK(LiveMidiControlMap{}.valid());
    for (const auto member : {&LiveMidiControlMap::cutoff, &LiveMidiControlMap::resonance,
                              &LiveMidiControlMap::envMod}) {
        for (const uint8_t cc : std::array<uint8_t, 6>{64, 120, 121, 123, 127, 255}) {
            LiveMidiControlMap map;
            map.*member = cc;
            CHECK_FALSE(map.valid());
            CHECK_THROWS_AS(LiveMidiRenderer(48000, 512, 1, -18, map), std::invalid_argument);
        }
    }
    for (const auto map : {LiveMidiControlMap{71, 71, 1}, LiveMidiControlMap{74, 74, 1},
                           LiveMidiControlMap{74, 71, 74}, LiveMidiControlMap{74, 1, 1}}) {
        CHECK_FALSE(map.valid());
        CHECK_THROWS_AS(LiveMidiRenderer(48000, 512, 1, -18, map), std::invalid_argument);
    }
    CHECK_NOTHROW(LiveMidiRenderer(48000, 512, 1, -18, LiveMidiControlMap{0, 119, 65}));
}

TEST_CASE("live MIDI remapped controls preserve exact equivalent stream PCM") {
    // Include explicit defaults, three reassigned routes, permutations of the
    // original CCs, and boundary numbers. Each stream uses the same DSP values.
    for (const double rate : {44100.0, 48000.0}) {
        for (const auto map : {LiveMidiControlMap{}, LiveMidiControlMap{70, 22, 21},
                              LiveMidiControlMap{1, 74, 71}, LiveMidiControlMap{0, 119, 65}}) {
            LiveMidiRenderer standard(rate, 512, 1, -18);
            LiveMidiRenderer mapped(rate, 512, 1, -18, map);
            send(standard, {0x90, 60, 100}); send(mapped, {0x90, 60, 100});
            CHECK(render(standard, 333) == render(mapped, 333));
            for (const auto values : {std::array<uint8_t, 3>{0, 0, 0},
                                       std::array<uint8_t, 3>{80, 127, 65},
                                       std::array<uint8_t, 3>{127, 10, 127},
                                       std::array<uint8_t, 3>{32, 70, 11}}) {
                send(standard, {0xb0, 74, values[0], 0xb0, 71, values[1], 0xb0, 1, values[2]});
                send(mapped, {0xb0, map.cutoff, values[0], 0xb0, map.resonance, values[1],
                              0xb0, map.envMod, values[2]});
                const auto output = render(standard, 2049);
                CHECK(output == render(mapped, 2049));
                CHECK(power(output) > 0);
            }
            send(standard, {0x80, 60, 0}); send(mapped, {0x80, 60, 0});
            CHECK(render(standard, 2400) == render(mapped, 2400));
            CHECK(silent(render(mapped, 512)));
            CHECK(mapped.stats().ignoredMessages == 0);
        }
    }
}

TEST_CASE("live MIDI reassignment removes old routes and still filters channels") {
    const LiveMidiControlMap map{70, 22, 21};
    LiveMidiRenderer reference(48000, 512, 2, -18, map);
    LiveMidiRenderer changed(48000, 512, 2, -18, map);
    send(reference, {0x91, 60, 100}); send(changed, {0x91, 60, 100});
    CHECK(render(reference, 1024) == render(changed, 1024));
    send(changed, {0xb1, 74, 0, 0xb1, 71, 127, 0xb1, 1, 0,
                   0xb0, 70, 0, 0xb0, 22, 127, 0xb0, 21, 0});
    CHECK(render(reference, 2048) == render(changed, 2048));
    CHECK(changed.stats().ignoredMessages == 6);
    send(changed, {0xb1, 70, 0});
    CHECK(render(reference, 2048) != render(changed, 2048));
    CHECK(changed.stats().ignoredMessages == 6);
}

TEST_CASE("live MIDI custom routes preserve sustain all notes off reset and panic") {
    LiveMidiRenderer renderer(48000, 512, 1, -18, LiveMidiControlMap{70, 22, 21});
    send(renderer, {0xb0, 70, 90, 0xb0, 22, 30, 0xb0, 21, 80,
                    0x90, 69, 100, 0xe0, 127, 127});
    CHECK(frequency(renderer) == doctest::Approx(493.883).epsilon(0.02));
    send(renderer, {0xb0, 121, 0});
    CHECK(frequency(renderer) == doctest::Approx(440).epsilon(0.02));
    send(renderer, {0xb0, 64, 127, 0xb0, 123, 0});
    CHECK(power(render(renderer, 1024)) > 1e-6);
    CHECK(renderer.stats().heldKeys == 0);
    CHECK(renderer.stats().sustainedKeys == 1);
    send(renderer, {0xb0, 64, 0}); render(renderer, 2400);
    CHECK(silent(render(renderer, 512)));
    send(renderer, {0x90, 60, 100, 0xb0, 64, 127, 0x80, 60, 0});
    CHECK(power(render(renderer, 1024)) > 1e-6);
    send(renderer, {0xb0, 121, 0}); render(renderer, 2400);
    CHECK(silent(render(renderer, 512)));
    send(renderer, {0x90, 60, 100}); render(renderer, 1024);
    send(renderer, {0xb0, 120, 0}); CHECK(silent(render(renderer, 1)));
    send(renderer, {0x90, 60, 100}); render(renderer, 1024);
    send(renderer, {0xff}); CHECK(silent(render(renderer, 1)));
    CHECK(renderer.stats().panics == 2);
    CHECK(renderer.stats().ignoredMessages == 0);
}

TEST_CASE("live MIDI input batches are bounded and timestamps do not pretend frame scheduling") {
    LiveMidiRenderer renderer(48000, 512, 1, -18);
    std::array<uint8_t, 300> realtime{}; realtime.fill(0xf8);
    renderer.receive(realtime, std::numeric_limits<uint64_t>::max());
    send(renderer, {0x90, 60, 100}, std::numeric_limits<uint64_t>::max());
    CHECK(silent(render(renderer, 512)));
    CHECK(renderer.stats().messages == 256);
    CHECK(power(render(renderer, 512)) > 1e-6);
    CHECK(renderer.stats().messages == 301);
    LiveMidiRenderer early(48000, 512, 1, -18), future(48000, 512, 1, -18);
    send(early, {0x90, 60, 100}, 0);
    send(future, {0x90, 60, 100}, std::numeric_limits<uint64_t>::max());
    CHECK(render(early, 1024) == render(future, 1024));
}

TEST_CASE("live MIDI loss and malformed or interrupted input latch silence") {
    SUBCASE("queue overflow cannot leave a held voice sounding") {
        LiveMidiRenderer renderer(48000, 512, 1, -18);
        send(renderer, {0x90, 60, 100}); render(renderer, 512);
        std::array<uint8_t, 1024> events{}; events.fill(0xf8);
        renderer.receive(events, 0);
        std::array<float, 1024> output{}; output.fill(1);
        CHECK_FALSE(renderer.renderBlock(output, 512));
        CHECK(std::all_of(output.begin(), output.end(), [](float x) { return x == 0; }));
        CHECK(renderer.stats().droppedMessages == 1);
        CHECK(renderer.stats().faults == 1);
        CHECK(renderer.stats().stopped);
        CHECK_FALSE(renderer.renderBlock(output, 512));
        CHECK(renderer.stats().faults == 1);
    }
    SUBCASE("orphan byte") {
        LiveMidiRenderer renderer(48000, 512, 1, -18);
        send(renderer, {60});
        std::array<float, 2> output{1, 1};
        CHECK_FALSE(renderer.renderBlock(output, 1));
        CHECK(output == std::array<float, 2>{0, 0});
        CHECK(renderer.stats().malformedBytes == 1);
    }
    SUBCASE("new status interrupts a partial message") {
        LiveMidiRenderer renderer(48000, 512, 1, -18);
        send(renderer, {0x90, 60, 0x80, 60, 0});
        std::array<float, 2> output{};
        CHECK_FALSE(renderer.renderBlock(output, 1));
        CHECK(renderer.stats().interruptedMessages == 1);
    }
}

TEST_CASE("live MIDI invalid blocks fail closed while explicit stop is clean and permanent") {
    SUBCASE("small output span") {
        LiveMidiRenderer renderer(48000, 512, 1, -18);
        std::array<float, 3> output{1, 1, 1};
        CHECK_FALSE(renderer.renderBlock(output, 2));
        CHECK(output == std::array<float, 3>{0, 0, 0});
        CHECK(renderer.stats().stopped);
    }
    SUBCASE("oversized block") {
        LiveMidiRenderer renderer(48000, 1, 1, -18);
        std::array<float, 4> output{1, 1, 1, 1};
        CHECK_FALSE(renderer.renderBlock(output, 2));
        CHECK(std::all_of(output.begin(), output.end(), [](float x) { return x == 0; }));
    }
    SUBCASE("control stop") {
        LiveMidiRenderer renderer(48000, 512, 1, -18);
        send(renderer, {0x90, 60, 100}); render(renderer, 512);
        renderer.requestStop();
        CHECK(silent(render(renderer, 512)));
        send(renderer, {0x90, 62, 100});
        CHECK(silent(render(renderer, 512)));
        CHECK(renderer.stats().messages == 1);
        CHECK(renderer.stats().faults == 0);
        CHECK(renderer.stats().panics == 1);
    }
}

TEST_CASE("live MIDI zero frames preserve pending events and SysEx never becomes a note") {
    LiveMidiRenderer renderer(48000, 512, 1, -18);
    send(renderer, {0xf0, 1, 2, 3, 0xf7, 0x90, 60, 100});
    CHECK(renderer.renderBlock({}, 0));
    CHECK(renderer.stats().messages == 0);
    CHECK(power(render(renderer, 512)) > 1e-6);
    CHECK(renderer.stats().messages == 1);
}

TEST_CASE("live MIDI receive and render operate concurrently with atomic observations") {
    LiveMidiRenderer renderer(48000, 128, 1, -18);
    constexpr uint64_t pairs = 1000;
    std::atomic<bool> begin{false}, done{false}, timedOut{false};
    std::atomic<bool> consistentVoiceState{true};
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    std::jthread producer([&] {
        while (!begin.load(std::memory_order_acquire)) std::this_thread::yield();
        const auto observe = [&] {
            const auto state = renderer.stats();
            const bool idle = state.heldKeys == 0 && state.activeNote == -1;
            const bool held = state.heldKeys == 1 && state.activeNote >= 48 && state.activeNote < 72;
            if ((!idle && !held) || state.sustainedKeys != 0 || state.sustain)
                consistentVoiceState.store(false, std::memory_order_relaxed);
            return state;
        };
        for (uint64_t i = 0; i < pairs; ++i) {
            while (i * 2 > observe().messages + 32) {
                if (std::chrono::steady_clock::now() >= deadline) { timedOut = true; done = true; return; }
                std::this_thread::yield();
            }
            const std::array<uint8_t, 6> bytes{0x90, static_cast<uint8_t>(48 + i % 24), 100,
                                             0x80, static_cast<uint8_t>(48 + i % 24), 0};
            renderer.receive(bytes, i);
            observe();
        }
        done.store(true, std::memory_order_release);
    });
    std::array<float, 256> output{};
    begin.store(true, std::memory_order_release);
    bool healthy = true;
    while ((!done.load(std::memory_order_acquire) || renderer.stats().messages < pairs * 2) &&
           std::chrono::steady_clock::now() < deadline) {
        healthy = renderer.renderBlock(output, 128) && healthy;
        std::this_thread::yield();
    }
    producer.join();
    CHECK_FALSE(timedOut.load());
    CHECK(consistentVoiceState.load());
    CHECK(healthy);
    CHECK(renderer.stats().messages == pairs * 2);
    CHECK(renderer.stats().notesStarted == pairs);
    CHECK(renderer.stats().droppedMessages == 0);
    CHECK(renderer.stats().droppedInputChunks == 0);
    CHECK(renderer.stats().faults == 0);
}
