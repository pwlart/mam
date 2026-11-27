#include "LiveMidiRenderer.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace mam::live {
namespace {
uint64_t controlPair(float applied, uint32_t revision) noexcept {
    return static_cast<uint64_t>(std::bit_cast<uint32_t>(applied)) |
        (static_cast<uint64_t>(revision) << 32);
}
Tb303ExtParams voiceParams() {
    Tb303ExtParams params;
    params.envMode = 0; // Own the amplitude gate here; preserve legacy DSP.
    params.glideMs = 5;
    params.ampGain = 0.8f;
    params.filterAlgo = 0;
    params.resonance = 0.3f;
    params.drive = 0.08f;
    return params;
}
}

LiveMidiRenderer::LiveMidiRenderer(double sampleRate, uint32_t maxFrames,
                                 uint8_t channel, float gainDb, LiveMidiControlMap controls,
                                 LiveInstrument instrument, AudioHistory* history)
    : synth_(voiceParams(), sampleRate), poly_(sampleRate), history_(history),
      maxFrames_(maxFrames), channel_(channel), controls_(controls), instrument_(instrument),
      gain_(std::pow(10.0f, gainDb / 20.0f)),
      targetGain_(gain_), targetGainDb_(gainDb),
      attackStep_(static_cast<float>(1.0 / (sampleRate * 0.005))),
      releaseStep_(static_cast<float>(1.0 / (sampleRate * 0.040))),
      controlSmooth_(static_cast<float>(1.0 - std::exp(-1.0 / (sampleRate * 0.005)))) {
    if (!std::isfinite(sampleRate) || sampleRate < 8000 || sampleRate > 192000)
        throw std::invalid_argument("Live MIDI sample rate must be 8000..192000 Hz");
    if (maxFrames == 0 || maxFrames > 65536)
        throw std::invalid_argument("Live MIDI maximum block must be 1..65536 frames");
    if (channel < 1 || channel > 16)
        throw std::invalid_argument("Live MIDI channel must be 1..16");
    if (!std::isfinite(gainDb) || gainDb < -60 || gainDb > -6)
        throw std::invalid_argument("Live MIDI gain must be -60..-6 dB");
    if (!controls.valid())
        throw std::invalid_argument("Live MIDI CC routes must be distinct, 0..119 excluding sustain CC64");
    if (!validLiveInstrument(instrument))
        throw std::invalid_argument("Live MIDI instrument must be Acid or Poly");
    if (history_ && history_->sampleRate() != sampleRate)
        throw std::invalid_argument("Capture sample rate must match the renderer");
    for (auto& request : parameterRequests_)
        request.store(controlPair(std::numeric_limits<float>::quiet_NaN(), 0), std::memory_order_relaxed);
    guiTargets_.fill(std::numeric_limits<float>::quiet_NaN());
    for (auto& value : publishedGuiValues_)
        value.store(std::numeric_limits<float>::quiet_NaN(), std::memory_order_relaxed);
    parameterTargets_[static_cast<size_t>(LiveParameter::GainDb)] = gainDb;
    for (size_t index = 0; index < parameterTargets_.size(); ++index)
        publishedControls_[index].store(controlPair(parameterTargets_[index], guiRevisions_[index]), std::memory_order_relaxed);
}

void LiveMidiRenderer::receive(std::span<const uint8_t> bytes, uint64_t hostTime) noexcept {
    if (!stopped_.load(std::memory_order_acquire)) inbox_.receive(bytes, hostTime);
}

void LiveMidiRenderer::requestStop() noexcept {
    stopped_.store(true, std::memory_order_release);
}

bool LiveMidiRenderer::setParameter(LiveParameter parameter, float value, uint32_t revision) noexcept {
    if (!validLiveParameter(instrument_, parameter, value) || stopped_.load(std::memory_order_acquire)) return false;
    parameterRequests_[static_cast<size_t>(parameter)].store(controlPair(value, revision), std::memory_order_release);
    return true;
}

void LiveMidiRenderer::requestPanic() noexcept {
    panicRequested_.store(true, std::memory_order_release);
}

void LiveMidiRenderer::applyParameters() noexcept {
    for (size_t index = 0; index < parameterRequests_.size(); ++index) {
        const auto request = parameterRequests_[index].exchange(
            controlPair(std::numeric_limits<float>::quiet_NaN(), 0), std::memory_order_acq_rel);
        const float value = std::bit_cast<float>(static_cast<uint32_t>(request));
        if (!std::isfinite(value)) continue;
        guiTargets_[index] = value;
        guiRevisions_[index] = static_cast<uint32_t>(request >> 32);
        parameterTargets_[index] = value;
        switch (static_cast<LiveParameter>(index)) {
            case LiveParameter::CutoffHz: targetCutoff_ = value; break;
            case LiveParameter::Resonance: targetResonance_ = value; break;
            case LiveParameter::EnvelopeMod: targetEnvMod_ = value; break;
            case LiveParameter::GainDb:
                targetGainDb_ = value;
                targetGain_ = std::pow(10.0f, value / 20.0f);
                break;
            case LiveParameter::Waveform:
            case LiveParameter::AttackMs:
            case LiveParameter::DecayMs:
            case LiveParameter::Sustain:
            case LiveParameter::ReleaseMs:
            case LiveParameter::GlideMs:
            case LiveParameter::Drive:
            case LiveParameter::TuneSemitones: break;
        }
    }
}

void LiveMidiRenderer::updatePolyParameters() noexcept {
    const auto value = [this](LiveParameter parameter) {
        return parameterTargets_[static_cast<size_t>(parameter)];
    };
    PolySynthParameters parameters;
    parameters.waveform = static_cast<int>(value(LiveParameter::Waveform));
    parameters.cutoffHz = targetCutoff_;
    parameters.resonance = targetResonance_;
    parameters.envelopeMod = targetEnvMod_;
    parameters.attackMs = value(LiveParameter::AttackMs);
    parameters.decayMs = value(LiveParameter::DecayMs);
    parameters.sustain = value(LiveParameter::Sustain);
    parameters.releaseMs = value(LiveParameter::ReleaseMs);
    parameters.glideMs = value(LiveParameter::GlideMs);
    parameters.drive = value(LiveParameter::Drive);
    parameters.tuneSemitones = value(LiveParameter::TuneSemitones);
    poly_.setParameters(parameters);
}

bool LiveMidiRenderer::inputFault() const noexcept {
    return inbox_.droppedMessages() != 0 || inbox_.droppedInputChunks() != 0 ||
           inbox_.streamDiscontinuities() != 0 || inbox_.malformedBytes() != 0 ||
           inbox_.interruptedMessages() != 0;
}

bool LiveMidiRenderer::fail(std::span<float> output) noexcept {
    if (faults_.load(std::memory_order_relaxed) == 0)
        faults_.store(1, std::memory_order_relaxed);
    stopped_.store(true, std::memory_order_release);
    if (!silenced_) { panic(); silenced_ = true; }
    std::fill(output.begin(), output.end(), 0.0f);
    meter_.store(0, std::memory_order_relaxed);
    publishVoiceState();
    return false;
}

void LiveMidiRenderer::panic() noexcept {
    keys_.fill({});
    activeNote_ = -1;
    sustain_ = false;
    amplitude_ = targetAmplitude_ = 0;
    if (instrument_ == LiveInstrument::Poly) poly_.panic();
    panics_.fetch_add(1, std::memory_order_relaxed);
}

void LiveMidiRenderer::selectNote(bool retrigger) noexcept {
    if (instrument_ == LiveInstrument::Poly) return;
    int selected = -1;
    uint64_t newest = 0;
    for (size_t note = 0; note < keys_.size(); ++note) {
        const auto& key = keys_[note];
        if ((key.pressed || key.sustained) && key.order > newest) {
            selected = static_cast<int>(note);
            newest = key.order;
        }
    }
    if (selected < 0) {
        activeNote_ = -1;
        targetAmplitude_ = 0;
        return;
    }
    const float velocity = static_cast<float>(keys_[static_cast<size_t>(selected)].velocity) / 127.0f;
    if (selected != activeNote_ || retrigger)
        synth_.noteOn(static_cast<float>(selected) + bend_, velocity, 0);
    activeNote_ = selected;
    lastAcidPitch_ = selected;
    targetAmplitude_ = velocity;
}

void LiveMidiRenderer::noteOn(uint8_t note, uint8_t velocity) noexcept {
    auto& key = keys_[note];
    if (order_ == std::numeric_limits<uint64_t>::max()) {
        faults_.store(1, std::memory_order_relaxed);
        stopped_.store(true, std::memory_order_release);
        return;
    }
    // This is one keyboard gate per pitch, not a stack of polyphonic voices.
    // A duplicate/retrigger must not require a second physical key release.
    if (key.pressed) duplicateNoteOns_.fetch_add(1, std::memory_order_relaxed);
    key.pressed = true;
    key.order = ++order_;
    key.velocity = velocity;
    key.sustained = false;
    notesStarted_.fetch_add(1, std::memory_order_relaxed);
    if (instrument_ == LiveInstrument::Poly) poly_.noteOn(note, velocity);
    else selectNote(true);
}

void LiveMidiRenderer::noteOff(uint8_t note) noexcept {
    auto& key = keys_[note];
    noteOffs_.fetch_add(1, std::memory_order_relaxed);
    if (!key.pressed) {
        unmatchedNoteOffs_.fetch_add(1, std::memory_order_relaxed);
        ignoredMessages_.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    key.pressed = false;
    key.sustained = sustain_;
    if (instrument_ == LiveInstrument::Poly) poly_.noteOff(note);
    else selectNote();
}

void LiveMidiRenderer::releaseSustain() noexcept {
    sustain_ = false;
    for (auto& key : keys_) key.sustained = false;
    if (instrument_ == LiveInstrument::Poly) poly_.setSustain(false);
    else selectNote();
}

void LiveMidiRenderer::resetControllers() noexcept {
    targetCutoff_ = 800;
    targetResonance_ = 0.3f;
    targetEnvMod_ = 0.5f;
    bend_ = 0;
    releaseSustain();
    if (instrument_ == LiveInstrument::Poly) poly_.setPitchBend(0);
    else if (activeNote_ >= 0) synth_.setPitch(static_cast<float>(activeNote_));
}

void LiveMidiRenderer::handle(const hardware::MidiMessage& message) noexcept {
    if (message.status == 0xff) {
        observation_.observe(message.status, 0, 0);
        panic();
        resetControllers();
        return;
    }
    if (message.status >= 0xf0 || (message.status & 0x0f) + 1 != channel_) {
        ignoredMessages_.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    observation_.observe(message.status, message.data1, message.data2);
    const auto kind = message.status & 0xf0;
    if (kind == 0x90 && message.data2 != 0) {
        noteOn(message.data1, message.data2);
    } else if (kind == 0x80 || (kind == 0x90 && message.data2 == 0)) {
        noteOff(message.data1);
    } else if (kind == 0xe0) {
        const int value = static_cast<int>(message.data1) | (static_cast<int>(message.data2) << 7);
        const int distance = value - 8192;
        bend_ = 2.0f * static_cast<float>(distance) / (distance < 0 ? 8192.0f : 8191.0f);
        if (instrument_ == LiveInstrument::Poly) poly_.setPitchBend(bend_);
        else if (activeNote_ >= 0) synth_.setPitch(static_cast<float>(activeNote_) + bend_);
    } else if (kind == 0xb0) {
        const float normalized = static_cast<float>(message.data2) / 127.0f;
        if (message.data1 == controls_.envMod) { targetEnvMod_ = normalized; return; }
        if (message.data1 == controls_.cutoff) {
            targetCutoff_ = 80.0f * std::pow(100.0f, normalized);
            return;
        }
        if (message.data1 == controls_.resonance) { targetResonance_ = 0.6f * normalized; return; }
        switch (message.data1) {
            case 64:
                if (message.data2 >= 64) {
                    sustain_ = true;
                    if (instrument_ == LiveInstrument::Poly) poly_.setSustain(true);
                }
                else releaseSustain();
                break;
            case 120: panic(); break;
            case 121: resetControllers(); break;
            case 123:
                for (auto& key : keys_) {
                    if (key.pressed) key.sustained = sustain_;
                    key.pressed = false;
                }
                if (instrument_ == LiveInstrument::Poly) poly_.allNotesOff();
                else selectNote();
                break;
            default: ignoredMessages_.fetch_add(1, std::memory_order_relaxed); break;
        }
    } else {
        ignoredMessages_.fetch_add(1, std::memory_order_relaxed);
    }
}

float LiveMidiRenderer::renderAcidSample() noexcept {
    if (amplitude_ < targetAmplitude_)
        amplitude_ = std::min(targetAmplitude_, amplitude_ + attackStep_);
    else if (amplitude_ > targetAmplitude_)
        amplitude_ = std::max(targetAmplitude_, amplitude_ - releaseStep_);
    cutoff_ += controlSmooth_ * (targetCutoff_ - cutoff_);
    resonance_ += controlSmooth_ * (targetResonance_ - resonance_);
    envMod_ += controlSmooth_ * (targetEnvMod_ - envMod_);
    gain_ += controlSmooth_ * (targetGain_ - gain_);
    synth_.params().cutoffHz = cutoff_;
    synth_.params().resonance = resonance_;
    synth_.params().envMod = envMod_;

    glide_ += controlSmooth_ * (parameterTargets_[static_cast<size_t>(LiveParameter::GlideMs)] - glide_);
    drive_ += controlSmooth_ * (parameterTargets_[static_cast<size_t>(LiveParameter::Drive)] - drive_);
    synth_.params().glideMs = glide_;
    synth_.params().drive = drive_;
    const float previousTune = tune_;
    tune_ += controlSmooth_ * (parameterTargets_[static_cast<size_t>(LiveParameter::TuneSemitones)] - tune_);
    if (tune_ != previousTune) {
        synth_.params().tuneSemitones = tune_;
        if (activeNote_ >= 0) synth_.setPitch(static_cast<float>(activeNote_) + bend_);
    }
    const int waveform = static_cast<int>(parameterTargets_[static_cast<size_t>(LiveParameter::Waveform)]);
    if (waveform != synth_.params().waveform) {
        waveformGain_ = std::max(0.0f, waveformGain_ - attackStep_);
        if (waveformGain_ == 0) synth_.params().waveform = waveform;
    } else if (waveformGain_ < 1) {
        waveformGain_ = std::min(1.0f, waveformGain_ + attackStep_);
    }
    const float raw = amplitude_ > 0 ? synth_.process() : 0;
    if (!std::isfinite(raw) || !std::isfinite(amplitude_))
        return std::numeric_limits<float>::quiet_NaN();
    // Preserve the old expression exactly unless a waveform transition is active.
    return waveformGain_ == 1 ? gain_ * std::tanh(raw * amplitude_)
                             : gain_ * std::tanh(raw * amplitude_ * waveformGain_);
}

bool LiveMidiRenderer::renderBlock(std::span<float> output, uint32_t frames) noexcept {
    callbacks_.fetch_add(1, std::memory_order_relaxed);
    if (frames > maxFrames_ || output.size() < static_cast<size_t>(frames) * 2)
        return fail(output);
    if (faults_.load(std::memory_order_relaxed) != 0 || inputFault()) return fail(output);
    if (stopped_.load(std::memory_order_acquire)) {
        if (!silenced_) { panic(); silenced_ = true; }
        std::fill(output.begin(), output.end(), 0.0f);
        meter_.store(0, std::memory_order_relaxed);
        publishVoiceState();
        capture(output, frames);
        return true;
    }
    if (frames == 0) return true; // Zero-frame callbacks do not consume events.
    const auto oldFrames = renderedFrames_.load(std::memory_order_relaxed);
    if (frames > std::numeric_limits<uint64_t>::max() - oldFrames) return fail(output);

    applyParameters();
    // New notes capture the pending ADSR settings, including a preset admitted
    // before activation. MIDI filter CCs in this block still take precedence.
    if (instrument_ == LiveInstrument::Poly) updatePolyParameters();
    hardware::MidiMessage message;
    if (panicRequested_.exchange(false, std::memory_order_acq_rel)) {
        panic();
        uint64_t discarded = 0;
        for (; discarded < hardware::MidiInbox::capacity() && inbox_.pop(message); ++discarded) {}
        panicDiscardedMessages_.fetch_add(discarded, std::memory_order_relaxed);
        if (inputFault()) return fail(output);
        std::fill(output.begin(), output.end(), 0.0f);
        meter_.store(0, std::memory_order_relaxed);
        renderedFrames_.store(oldFrames + frames, std::memory_order_relaxed);
        publishVoiceState();
        capture(output, frames);
        return true;
    }
    for (size_t count = 0; count < 256 && inbox_.pop(message); ++count) {
        messages_.fetch_add(1, std::memory_order_relaxed);
        handle(message);
        if (faults_.load(std::memory_order_relaxed) != 0) return fail(output);
    }
    if (inputFault()) return fail(output);
    if (instrument_ == LiveInstrument::Poly) updatePolyParameters();
    float maximum = peak_.load(std::memory_order_relaxed);
    float blockMaximum = 0;
    for (uint32_t frame = 0; frame < frames; ++frame) {
        float sample;
        if (instrument_ == LiveInstrument::Acid) sample = renderAcidSample();
        else {
            gain_ += controlSmooth_ * (targetGain_ - gain_);
            const float raw = poly_.process();
            if (!std::isfinite(raw)) return fail(output);
            sample = gain_ * std::tanh(raw);
        }
        if (!std::isfinite(sample)) return fail(output);
        output[static_cast<size_t>(frame) * 2] = sample;
        output[static_cast<size_t>(frame) * 2 + 1] = sample;
        maximum = std::max(maximum, std::abs(sample));
        blockMaximum = std::max(blockMaximum, std::abs(sample));
    }
    // A stop or detected loss arriving during DSP silences this entire block.
    if (inputFault()) return fail(output);
    if (stopped_.load(std::memory_order_acquire)) {
        if (!silenced_) { panic(); silenced_ = true; }
        std::fill(output.begin(), output.end(), 0.0f);
        meter_.store(0, std::memory_order_relaxed);
    } else {
        peak_.store(maximum, std::memory_order_relaxed);
        renderedFrames_.store(oldFrames + frames, std::memory_order_relaxed);
        meter_.store(blockMaximum, std::memory_order_relaxed);
    }
    publishVoiceState();
    capture(output, frames);
    return true;
}

void LiveMidiRenderer::capture(std::span<const float> output, uint32_t frames) noexcept {
    if (history_ && frames != 0)
        static_cast<void>(history_->write(output.first(static_cast<size_t>(frames) * 2), frames));
}

void LiveMidiRenderer::publishVoiceState() noexcept {
    parameterTargets_[static_cast<size_t>(LiveParameter::CutoffHz)] = targetCutoff_;
    parameterTargets_[static_cast<size_t>(LiveParameter::Resonance)] = targetResonance_;
    parameterTargets_[static_cast<size_t>(LiveParameter::EnvelopeMod)] = targetEnvMod_;
    parameterTargets_[static_cast<size_t>(LiveParameter::GainDb)] = targetGainDb_;
    for (size_t index = 0; index < parameterTargets_.size(); ++index) {
        publishedGuiValues_[index].store(guiTargets_[index], std::memory_order_relaxed);
        publishedControls_[index].store(controlPair(parameterTargets_[index], guiRevisions_[index]), std::memory_order_relaxed);
    }
    observation_.heldKeys = observation_.sustainedKeys = 0;
    for (size_t i = 0; i < keys_.size(); ++i) {
        const auto& key = keys_[i];
        observation_.keys[i] = {key.pressed || key.sustained ? key.velocity : uint8_t{0}, key.sustained};
        if (key.pressed) ++observation_.heldKeys;
        if (key.sustained) ++observation_.sustainedKeys;
    }
    observation_.sustain = sustain_;
    if (instrument_ == LiveInstrument::Poly) {
        observation_.voices = poly_.voicePitches();
        observation_.activeVoices = poly_.activeVoices();
        observation_.activeNote = poly_.activeNote();
        observation_.amplitudeActive = poly_.amplitudeActive();
        observation_.stolenVoices = poly_.stolenVoices();
    } else {
        observation_.amplitudeActive = amplitude_ > 0;
        observation_.activeVoices = observation_.amplitudeActive ? 1u : 0u;
        observation_.activeNote = activeNote_;
        observation_.voices[0] = observation_.amplitudeActive ? VoicePitch{lastAcidPitch_, activeNote_ < 0} : VoicePitch{};
    }
    observedBlocks_.publish(observation_);
}

LiveMidiStats LiveMidiRenderer::stats() const noexcept {
    LiveMidiStats result;
    result.instrument = instrument_;
    result.callbacks = callbacks_.load(std::memory_order_relaxed);
    result.renderedFrames = renderedFrames_.load(std::memory_order_relaxed);
    result.messages = messages_.load(std::memory_order_relaxed);
    result.ignoredMessages = ignoredMessages_.load(std::memory_order_relaxed);
    result.notesStarted = notesStarted_.load(std::memory_order_relaxed);
    result.duplicateNoteOns = duplicateNoteOns_.load(std::memory_order_relaxed);
    result.noteOffs = noteOffs_.load(std::memory_order_relaxed);
    result.unmatchedNoteOffs = unmatchedNoteOffs_.load(std::memory_order_relaxed);
    result.panics = panics_.load(std::memory_order_relaxed);
    result.faults = faults_.load(std::memory_order_relaxed);
    result.droppedMessages = inbox_.droppedMessages();
    result.droppedInputChunks = inbox_.droppedInputChunks();
    result.streamDiscontinuities = inbox_.streamDiscontinuities();
    result.malformedBytes = inbox_.malformedBytes();
    result.interruptedMessages = inbox_.interruptedMessages();
    result.peak = peak_.load(std::memory_order_relaxed);
    result.meterLeft = result.meterRight = meter_.load(std::memory_order_relaxed);
    for (size_t index = 0; index < result.parameterValues.size(); ++index) {
        const auto pair = publishedControls_[index].load(std::memory_order_relaxed);
        result.parameterValues[index] = std::bit_cast<float>(static_cast<uint32_t>(pair));
        result.parameterRevisions[index] = static_cast<uint32_t>(pair >> 32);
        result.guiParameterValues[index] = publishedGuiValues_[index].load(std::memory_order_relaxed);
    }
    result.cutoffHz = result.parameterValues[static_cast<size_t>(LiveParameter::CutoffHz)];
    result.resonance = result.parameterValues[static_cast<size_t>(LiveParameter::Resonance)];
    result.envelopeMod = result.parameterValues[static_cast<size_t>(LiveParameter::EnvelopeMod)];
    result.gainDb = result.parameterValues[static_cast<size_t>(LiveParameter::GainDb)];
    result.panicDiscardedMessages = panicDiscardedMessages_.load(std::memory_order_relaxed);
    result.stopped = stopped_.load(std::memory_order_acquire);
    result.controller = observedBlocks_.read();
    result.heldKeys = result.controller.heldKeys;
    result.sustainedKeys = result.controller.sustainedKeys;
    result.activeNote = result.controller.activeNote;
    result.sustain = result.controller.sustain;
    result.amplitudeActive = result.controller.amplitudeActive;
    result.activeVoices = result.controller.activeVoices;
    result.stolenVoices = result.controller.stolenVoices;
    return result;
}

} // namespace mam::live
