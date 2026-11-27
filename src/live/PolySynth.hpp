#pragma once

#include "ControllerObservation.hpp"
#include <array>
#include <cstddef>
#include <cstdint>

namespace mam::live {

struct PolySynthParameters {
    int waveform = 0; // Saw, square, triangle, sine.
    float cutoffHz = 800, resonance = 0.3f, envelopeMod = 0.5f;
    float attackMs = 10, decayMs = 250, sustain = 0.7f, releaseMs = 500;
    float glideMs = 5, drive = 0.08f, tuneSemitones = 0;
};

// A single render consumer owns this instrument and all its controls. MIDI/UI
// ingress must reach it through the live renderer's bounded command boundary.
// Eight fixed slots, one gate per pitch; no sample, device or graph dependency.
class PolySynth {
public:
    static constexpr size_t capacity = 8;

    explicit PolySynth(double sampleRate);
    void setParameters(const PolySynthParameters& parameters) noexcept;
    void noteOn(uint8_t note, uint8_t velocity) noexcept;
    void noteOff(uint8_t note) noexcept;
    void setSustain(bool enabled) noexcept;
    void setPitchBend(float semitones) noexcept;
    void allNotesOff() noexcept;
    void panic() noexcept;
    float process() noexcept;

    std::array<VoicePitch, capacity> voicePitches() const noexcept;
    uint32_t activeVoices() const noexcept;
    uint64_t stolenVoices() const noexcept;
    // Newest held or pedal-sustained pitch. Release tails alone report -1.
    int activeNote() const noexcept;
    bool amplitudeActive() const noexcept;

private:
    enum class Stage { Idle, Attack, Decay, Sustain, Release };
    struct Voice {
        Stage stage = Stage::Idle;
        int note = -1;
        bool pressed = false, sustained = false;
        uint64_t order = 0;
        uint32_t remaining = 0, tailRemaining = 0;
        float envelope = 0, envelopeTarget = 0;
        double envelopeStep = 0;
        float velocity = 0, targetVelocity = 0;
        float lastOutput = 0, tail = 0;
        double phase = 0, noteHz = 0, frequency = 0;
        double integrator1 = 0, integrator2 = 0;
    };

    uint32_t framesFor(float milliseconds) const noexcept;
    uint64_t nextOrder() noexcept;
    void beginStage(Voice& voice, Stage stage) noexcept;
    void advanceEnvelope(Voice& voice) noexcept;
    void release(Voice& voice) noexcept;
    void smoothParameters() noexcept;
    float renderVoice(Voice& voice, double pitchMultiplier, double glideCoefficient) noexcept;

    const double sampleRate_;
    const float smoothing_;
    const uint32_t transitionFrames_;
    const uint32_t stealFadeFrames_;
    PolySynthParameters target_, current_;
    std::array<Voice, capacity> voices_{};
    std::array<float, 4> waveWeights_{{1, 0, 0, 0}}, waveSteps_{};
    uint32_t waveRemaining_ = 0;
    uint64_t order_ = 0, stolen_ = 0;
    float bend_ = 0, targetBend_ = 0;
    bool sustain_ = false;
};

} // namespace mam::live
