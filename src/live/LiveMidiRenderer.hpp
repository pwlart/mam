#pragma once

#include "LiveMidiControlMap.hpp"
#include "LiveParameters.hpp"
#include "AudioHistory.hpp"
#include "PolySynth.hpp"
#include "../hardware/MidiInbox.hpp"
#include "../instruments/tb303/Tb303ExtSynth.hpp"
#include <array>
#include <atomic>
#include <cstdint>
#include <span>

namespace mam::live {

struct LiveMidiStats {
    ControllerObservation controller;
    LiveInstrument instrument = LiveInstrument::Acid;
    uint64_t callbacks = 0, renderedFrames = 0, messages = 0;
    uint64_t ignoredMessages = 0, notesStarted = 0, panics = 0, faults = 0;
    uint64_t duplicateNoteOns = 0, noteOffs = 0, unmatchedNoteOffs = 0;
    uint64_t droppedMessages = 0, droppedInputChunks = 0, streamDiscontinuities = 0;
    uint64_t malformedBytes = 0, interruptedMessages = 0;
    float peak = 0;
    // Last GUI target actually consumed, independent of subsequent MIDI CCs.
    // NaN means no GUI target has yet been consumed for this parameter.
    std::array<float, liveParameterCount> guiParameterValues{};
    std::array<uint32_t, liveParameterCount> parameterRevisions{};
    // Latest completed block (not a peak-hold meter or an atomic snapshot of
    // every field below). Both instruments render mono duplicated into L/R.
    float meterLeft = 0, meterRight = 0;
    float cutoffHz = 800, resonance = 0.3f, envelopeMod = 0.5f, gainDb = -18;
    uint64_t panicDiscardedMessages = 0;
    bool stopped = false;
    // One coherent voice snapshot from the latest completed render block.
    // Counts above may advance independently; this is not an event trace.
    uint32_t heldKeys = 0, sustainedKeys = 0;
    uint32_t activeVoices = 0;
    uint64_t stolenVoices = 0;
    int activeNote = -1;
    bool sustain = false, amplitudeActive = false;
    // Applied control targets, not per-sample smoothing positions. Individual
    // parameters may advance independently of the coherent voice snapshot.
    std::array<float, liveParameterCount> parameterValues = defaultLiveParameterValues();
};

// One audio consumer owns all voice state. MIDI callbacks may call receive();
// control may call requestStop()/setParameter()/requestPanic()/stats(). Construction precedes both. Destruction
// requires all callers to have stopped. This path does not use the graph queue.
// Input is applied in received order at block boundaries, at most 256 messages
// per call. Host timestamps are not mapped to audio frames in this first mode.
class LiveMidiRenderer {
public:
    LiveMidiRenderer(double sampleRate, uint32_t maxFrames, uint8_t channel, float gainDb,
                     LiveMidiControlMap controls = {}, LiveInstrument instrument = LiveInstrument::Acid,
                     AudioHistory* history = nullptr);
    void receive(std::span<const uint8_t> bytes, uint64_t hostTime) noexcept;
    bool renderBlock(std::span<float> interleavedStereo, uint32_t frames) noexcept;
    void requestStop() noexcept;
    // Coalescing latest-value requests, independent of the MIDI inbox. Finite
    // in-range requests are applied before MIDI at the next nonzero block;
    // MIDI in that block wins conflicting filter targets. No queue or wait.
    bool setParameter(LiveParameter parameter, float value, uint32_t revision = 0) noexcept;
    // At the next nonzero block: clear held/sustained voices, discard at most
    // inbox capacity complete messages (including all queued at observation),
    // and silence that block. Arrivals after this drain play on later blocks.
    // Requests coalesce; the discarded count is explicit in telemetry.
    void requestPanic() noexcept;
    LiveMidiStats stats() const noexcept;

private:
    struct Key {
        bool pressed = false;
        uint64_t order = 0;
        uint8_t velocity = 0;
        bool sustained = false;
    };
    void handle(const hardware::MidiMessage& message) noexcept;
    void noteOn(uint8_t note, uint8_t velocity) noexcept;
    void noteOff(uint8_t note) noexcept;
    void selectNote(bool retrigger = false) noexcept;
    void releaseSustain() noexcept;
    void panic() noexcept;
    void resetControllers() noexcept;
    void publishVoiceState() noexcept;
    void applyParameters() noexcept;
    void updatePolyParameters() noexcept;
    float renderAcidSample() noexcept;
    void capture(std::span<const float> output, uint32_t frames) noexcept;
    bool inputFault() const noexcept;
    bool fail(std::span<float> output) noexcept;

    static_assert(std::atomic<uint64_t>::is_always_lock_free);
    static_assert(std::atomic<uint32_t>::is_always_lock_free);
    static_assert(std::atomic<float>::is_always_lock_free);
    static_assert(std::atomic<bool>::is_always_lock_free);
    hardware::MidiInbox inbox_;
    Tb303ExtSynth synth_;
    PolySynth poly_;
    AudioHistory* const history_; // Prepared owner outlives every render call.
    std::array<float, liveParameterCount> guiTargets_{}; // Audio-consumer owned.
    std::array<uint32_t, liveParameterCount> guiRevisions_{};
    std::array<std::atomic<float>, liveParameterCount> publishedGuiValues_{};
    std::array<Key, 128> keys_{};
    const uint32_t maxFrames_;
    const uint8_t channel_;
    const LiveMidiControlMap controls_;
    const LiveInstrument instrument_;
    float gain_, targetGain_, targetGainDb_;
    const float attackStep_, releaseStep_;
    uint64_t order_ = 0;
    int activeNote_ = -1;
    bool sustain_ = false, silenced_ = false;
    float amplitude_ = 0, targetAmplitude_ = 0, bend_ = 0;
    float cutoff_ = 800, targetCutoff_ = 800;
    float resonance_ = 0.3f, targetResonance_ = 0.3f;
    float envMod_ = 0.5f, targetEnvMod_ = 0.5f;
    float glide_ = 5, drive_ = 0.08f, tune_ = 0;
    // Acid waveform switches use a short fade down/up; the default sound path
    // retains exactly the original arithmetic when there is no switch.
    float waveformGain_ = 1;
    std::array<float, liveParameterCount> parameterTargets_ = defaultLiveParameterValues();
    const float controlSmooth_;
    std::atomic<bool> stopped_{false};
    std::atomic<uint64_t> callbacks_{0}, renderedFrames_{0}, messages_{0};
    std::atomic<uint64_t> ignoredMessages_{0}, notesStarted_{0}, panics_{0}, faults_{0};
    std::atomic<uint64_t> duplicateNoteOns_{0}, noteOffs_{0}, unmatchedNoteOffs_{0};
    ControllerObservation observation_; // Audio thread only.
    ControllerObservationBuffer observedBlocks_;
    int lastAcidPitch_ = -1; // Carries the release pitch after its input gate closes.
    std::atomic<float> peak_{0};
    std::atomic<float> meter_{0};
    std::array<std::atomic<uint64_t>, liveParameterCount> parameterRequests_{};
    // Per-parameter applied target + consumed command revision in one word.
    std::array<std::atomic<uint64_t>, liveParameterCount> publishedControls_{};
    std::atomic<bool> panicRequested_{false};
    std::atomic<uint64_t> panicDiscardedMessages_{0};
};

} // namespace mam::live
