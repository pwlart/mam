#include "live/PolySynth.hpp"
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <vector>

namespace {
using mam::live::PolySynth;
using mam::live::PolySynthParameters;

PolySynthParameters clearTone() {
    PolySynthParameters p;
    p.waveform = 3;
    p.cutoffHz = 8000;
    p.resonance = 0;
    p.envelopeMod = 0;
    p.attackMs = 1;
    p.decayMs = 5;
    p.sustain = 1;
    p.releaseMs = 25;
    p.glideMs = 0;
    p.drive = 0;
    return p;
}

std::vector<float> polyRender(PolySynth& synth, size_t frames) {
    std::vector<float> result(frames);
    for (auto& sample : result) sample = synth.process();
    return result;
}

void advance(PolySynth& synth, size_t frames) {
    for (size_t i = 0; i < frames; ++i) (void)synth.process();
}

double component(const std::vector<float>& samples, double rate, double frequency) {
    double real = 0, imaginary = 0;
    for (size_t i = 0; i < samples.size(); ++i) {
        const double phase = 2 * std::numbers::pi_v<double> * frequency * static_cast<double>(i) / rate;
        real += samples[i] * std::cos(phase);
        imaginary += samples[i] * std::sin(phase);
    }
    return std::hypot(real, imaginary) / static_cast<double>(samples.size());
}

bool allSilent(const std::vector<float>& samples) {
    return std::all_of(samples.begin(), samples.end(), [](float sample) { return sample == 0; });
}
}

TEST_CASE("poly synth rejects invalid rates before numeric conversion") {
    CHECK_THROWS_AS(PolySynth(0), std::invalid_argument);
    CHECK_THROWS_AS(PolySynth(7999), std::invalid_argument);
    CHECK_THROWS_AS(PolySynth(192001), std::invalid_argument);
    CHECK_THROWS_AS(PolySynth{std::numeric_limits<double>::quiet_NaN()}, std::invalid_argument);
    CHECK_THROWS_AS(PolySynth{std::numeric_limits<double>::infinity()}, std::invalid_argument);
}

TEST_CASE("poly synth starts silent and uses a finite keyboard release") {
    PolySynth synth(8000);
    synth.setParameters(clearTone());
    CHECK(allSilent(polyRender(synth, 400)));
    CHECK(synth.activeVoices() == 0);
    CHECK(synth.activeNote() == -1);
    synth.noteOn(69, 127);
    advance(synth, 800);
    CHECK(synth.activeVoices() == 1);
    CHECK(synth.amplitudeActive());
    synth.noteOff(69);
    CHECK(synth.activeNote() == -1);
    advance(synth, 199); // 25 ms at 8 kHz = 200 frames.
    CHECK(synth.activeVoices() == 1);
    CHECK(synth.amplitudeActive());
    CHECK(synth.process() == 0);
    CHECK(synth.activeVoices() == 0);
    CHECK_FALSE(synth.amplitudeActive());
    CHECK(allSilent(polyRender(synth, 400)));
}

TEST_CASE("poly synth plays independent chord tones rather than newest-note priority") {
    PolySynth synth(48000);
    synth.setParameters(clearTone());
    synth.noteOn(69, 127);
    synth.noteOn(73, 127);
    synth.noteOn(76, 127);
    advance(synth, 2400);
    const auto chord = polyRender(synth, 48000);
    CHECK(synth.activeVoices() == 3);
    CHECK(component(chord, 48000, 440) > 0.04);
    CHECK(component(chord, 48000, 554.36526195) > 0.04);
    CHECK(component(chord, 48000, 659.25511383) > 0.04);
    synth.noteOff(73);
    advance(synth, 2400);
    const auto dyad = polyRender(synth, 48000);
    CHECK(synth.activeVoices() == 2);
    CHECK(component(dyad, 48000, 440) > 0.04);
    CHECK(component(dyad, 48000, 659.25511383) > 0.04);
    CHECK(component(dyad, 48000, 554.36526195) < 0.002);
}

TEST_CASE("poly synth summation matches isolated voices without voice-count pumping") {
    PolySynth chord(48000), first(48000), second(48000), third(48000);
    const auto p = clearTone();
    for (auto* synth : {&chord, &first, &second, &third}) synth->setParameters(p);
    chord.noteOn(60, 100); chord.noteOn(64, 90); chord.noteOn(67, 110);
    first.noteOn(60, 100); second.noteOn(64, 90); third.noteOn(67, 110);
    float difference = 0;
    for (size_t frame = 0; frame < 12000; ++frame) {
        if (frame == 4000) { chord.noteOff(64); second.noteOff(64); }
        const float expected = first.process() + second.process() + third.process();
        difference = std::max(difference, std::abs(chord.process() - expected));
    }
    CHECK(difference < 1e-7f);
    CHECK(chord.activeVoices() == 2);
}

TEST_CASE("poly synth duplicate notes retrigger one gate and zero velocity releases it") {
    PolySynth synth(48000);
    synth.setParameters(clearTone());
    synth.noteOn(60, 100);
    advance(synth, 500);
    synth.noteOn(60, 80);
    advance(synth, 500);
    CHECK(synth.activeVoices() == 1);
    CHECK(synth.stolenVoices() == 0);
    synth.noteOn(60, 0);
    advance(synth, 1200);
    CHECK(synth.activeVoices() == 0);
    CHECK(allSilent(polyRender(synth, 500)));
    synth.noteOff(60);
    CHECK(allSilent(polyRender(synth, 100)));
}

TEST_CASE("poly synth sustain retains released gates and releases only unheld notes") {
    PolySynth synth(48000);
    synth.setParameters(clearTone());
    synth.noteOn(60, 100); synth.noteOn(64, 100);
    synth.setSustain(true);
    synth.noteOff(60);
    advance(synth, 5000);
    CHECK(synth.activeVoices() == 2);
    synth.setSustain(false);
    advance(synth, 1200);
    CHECK(synth.activeVoices() == 1);
    CHECK(synth.activeNote() == 64);
    synth.setSustain(true);
    synth.allNotesOff();
    advance(synth, 5000);
    CHECK(synth.activeVoices() == 1);
    CHECK(synth.activeNote() == 64);
    synth.setSustain(false);
    advance(synth, 1200);
    CHECK(synth.activeVoices() == 0);
    CHECK(allSilent(polyRender(synth, 100)));
}

TEST_CASE("poly synth voice stealing is bounded and does not resurrect stolen keys") {
    PolySynth synth(48000);
    synth.setParameters(clearTone());
    for (uint8_t note = 60; note < 68; ++note) synth.noteOn(note, 100);
    advance(synth, 2000);
    CHECK(synth.activeVoices() == 8);
    synth.noteOn(72, 100); // The oldest held pitch (60) is stolen.
    CHECK(synth.activeVoices() == 8);
    CHECK(synth.stolenVoices() == 1);
    synth.noteOff(72);
    for (uint8_t note = 61; note < 68; ++note) synth.noteOff(note);
    advance(synth, 2000);
    CHECK(synth.activeVoices() == 0);
    CHECK(synth.activeNote() == -1);
    CHECK(allSilent(polyRender(synth, 500)));
    synth.noteOff(60); // Original key-up cannot release an unrelated new voice.
    CHECK(allSilent(polyRender(synth, 100)));
}

TEST_CASE("poly synth steals a release tail before an older held note") {
    PolySynth synth(48000);
    synth.setParameters(clearTone());
    for (uint8_t note = 60; note < 68; ++note) synth.noteOn(note, 100);
    advance(synth, 2000);
    synth.noteOff(63);
    synth.noteOn(72, 100);
    CHECK(synth.activeVoices() == 8);
    CHECK(synth.stolenVoices() == 1);
    for (uint8_t note = 61; note < 68; ++note) synth.noteOff(note);
    synth.noteOff(72);
    advance(synth, 2000);
    CHECK(synth.activeVoices() == 1);
    CHECK(synth.activeNote() == 60);
    CHECK(component(polyRender(synth, 48000), 48000, 261.6255653) > 0.02);
}

TEST_CASE("poly synth panic silences sustained voices and repeated stealing stays bounded") {
    PolySynth synth(48000);
    synth.setParameters(clearTone());
    synth.setSustain(true);
    float peak = 0;
    for (int i = 0; i < 30000; ++i) {
        synth.noteOn(static_cast<uint8_t>(40 + i % 60), 127);
        const float sample = synth.process();
        REQUIRE(std::isfinite(sample));
        peak = std::max(peak, std::abs(sample));
    }
    CHECK(synth.activeVoices() == 8);
    CHECK(synth.stolenVoices() > 0);
    CHECK(peak <= 2.0f);
    synth.panic();
    CHECK(synth.activeVoices() == 0);
    CHECK(synth.activeNote() == -1);
    CHECK_FALSE(synth.amplitudeActive());
    CHECK(allSilent(polyRender(synth, 500)));
    synth.noteOn(69, 100);
    advance(synth, 1000);
    synth.noteOff(69); // Panic also clears pedal state.
    advance(synth, 1200);
    CHECK(allSilent(polyRender(synth, 100)));
}

TEST_CASE("poly synth releases from current attack amplitude without long-ramp drift") {
    const double rate = 192000;
    PolySynth released(rate), held(rate);
    auto p = clearTone();
    p.attackMs = 3000;
    p.releaseMs = 8000;
    released.setParameters(p); held.setParameters(p);
    released.noteOn(69, 127); held.noteOn(69, 127);
    // Release at half of the 3-second attack. Filter modulation is disabled,
    // so the ongoing held reference has the same oscillator/filter signal.
    advance(released, 288000);
    advance(held, 288000);
    released.noteOff(69);
    // Compare the release to the reference's continuing original attack,
    // then its unity sustain, without exposing internal envelope state.
    constexpr size_t releaseFrames = 1536000;
    float maxDifference = 0;
    for (size_t i = 0; i < releaseFrames; ++i) {
        const float releaseSample = released.process();
        const float heldSample = held.process();
        const double releaseEnvelope = 0.5 * (1 - static_cast<double>(i + 1) / releaseFrames);
        const double heldEnvelope = std::min(1.0, 0.5 + static_cast<double>(i + 1) / 576000);
        const float expected = heldSample * static_cast<float>(releaseEnvelope / heldEnvelope);
        maxDifference = std::max(maxDifference, std::abs(releaseSample - expected));
    }
    CHECK(maxDifference < 1e-7f);
    CHECK_FALSE(released.amplitudeActive());
    CHECK(released.activeVoices() == 0);
    CHECK(allSilent(polyRender(released, 1000)));
}

TEST_CASE("poly synth pitch bend and tuning move a held pitch without a new attack") {
    PolySynth synth(48000);
    auto p = clearTone();
    p.attackMs = 1000;
    synth.setParameters(p);
    synth.noteOn(69, 127);
    advance(synth, 60000);
    synth.setPitchBend(2);
    p.tuneSemitones = 12;
    synth.setParameters(p);
    advance(synth, 4800);
    const auto samples = polyRender(synth, 48000);
    CHECK(synth.activeVoices() == 1);
    CHECK(component(samples, 48000, 987.7666025) > 0.04);
    CHECK(component(samples, 48000, 440) < 0.002);
}

TEST_CASE("poly synth waveforms and extreme controls stay finite across supported rates") {
    for (double rate : {8000.0, 44100.0, 48000.0, 96000.0, 192000.0}) {
        INFO("sample rate " << rate);
        PolySynth synth(rate);
        auto p = clearTone();
        p.resonance = 0.6f;
        p.envelopeMod = 1;
        p.drive = 1;
        p.tuneSemitones = 24;
        for (int waveform = 0; waveform < 4; ++waveform) {
            p.waveform = waveform;
            synth.setParameters(p);
            for (uint8_t note = 120; note < 128; ++note) synth.noteOn(note, 127);
            const auto samples = polyRender(synth, 5000);
            CHECK(std::all_of(samples.begin(), samples.end(), [](float sample) {
                return std::isfinite(sample) && std::abs(sample) <= 2.0f;
            }));
            synth.allNotesOff();
            advance(synth, static_cast<size_t>(rate / 20));
            CHECK(allSilent(polyRender(synth, 100)));
        }
    }
}

TEST_CASE("poly synth ignores invalid controller floats and bounds defensive parameter inputs") {
    PolySynth synth(48000);
    auto p = clearTone();
    p.cutoffHz = std::numeric_limits<float>::quiet_NaN();
    p.attackMs = std::numeric_limits<float>::infinity();
    p.waveform = 900;
    p.resonance = 1e30f;
    p.drive = -1e30f;
    synth.setParameters(p);
    synth.setPitchBend(std::numeric_limits<float>::infinity());
    synth.noteOn(255, 100);
    synth.noteOn(60, 255);
    CHECK(synth.activeVoices() == 0);
    synth.noteOn(60, 127);
    const auto samples = polyRender(synth, 5000);
    CHECK(std::all_of(samples.begin(), samples.end(), [](float sample) { return std::isfinite(sample); }));
}
