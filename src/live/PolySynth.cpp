#include "PolySynth.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace mam::live {
namespace {
constexpr double pi = std::numbers::pi_v<double>;

double validatedSampleRate(double value) {
    if (!std::isfinite(value) || value < 8000 || value > 192000)
        throw std::invalid_argument("Poly synth sample rate must be 8000..192000 Hz");
    return value;
}

float bounded(float value, float minimum, float maximum, float fallback) noexcept {
    return std::isfinite(value) ? std::clamp(value, minimum, maximum) : fallback;
}

double blep(double phase, double step) noexcept {
    if (phase < step) {
        const double t = phase / step;
        return t + t - t * t - 1;
    }
    if (phase > 1 - step) {
        const double t = (phase - 1) / step;
        return t * t + t + t + 1;
    }
    return 0;
}

float approach(float current, float target, float coefficient) noexcept {
    const float next = current + coefficient * (target - current);
    return std::abs(target - next) < 1e-7f ? target : next;
}
}

PolySynth::PolySynth(double sampleRate)
    : sampleRate_(validatedSampleRate(sampleRate)),
      smoothing_(static_cast<float>(1 - std::exp(-1 / (sampleRate_ * 0.005)))),
      transitionFrames_(static_cast<uint32_t>(sampleRate_ * 0.005)),
      stealFadeFrames_(static_cast<uint32_t>(sampleRate_ * 0.003)) {}

void PolySynth::setParameters(const PolySynthParameters& p) noexcept {
    PolySynthParameters next;
    next.waveform = std::clamp(p.waveform, 0, 3);
    next.cutoffHz = bounded(p.cutoffHz, 80, 8000, target_.cutoffHz);
    next.resonance = bounded(p.resonance, 0, 0.6f, target_.resonance);
    next.envelopeMod = bounded(p.envelopeMod, 0, 1, target_.envelopeMod);
    next.attackMs = bounded(p.attackMs, 1, 3000, target_.attackMs);
    next.decayMs = bounded(p.decayMs, 5, 5000, target_.decayMs);
    next.sustain = bounded(p.sustain, 0, 1, target_.sustain);
    next.releaseMs = bounded(p.releaseMs, 5, 8000, target_.releaseMs);
    next.glideMs = bounded(p.glideMs, 0, 500, target_.glideMs);
    next.drive = bounded(p.drive, 0, 1, target_.drive);
    next.tuneSemitones = bounded(p.tuneSemitones, -24, 24, target_.tuneSemitones);
    if (next.waveform != target_.waveform) {
        waveRemaining_ = transitionFrames_;
        for (size_t i = 0; i < waveWeights_.size(); ++i)
            waveSteps_[i] = ((static_cast<int>(i) == next.waveform ? 1.0f : 0.0f) - waveWeights_[i]) /
                            static_cast<float>(waveRemaining_);
    }
    target_ = next;
    // Preset admission while silent does not begin with the previous timbre.
    if (activeVoices() == 0) {
        current_ = target_;
        waveRemaining_ = 0;
        for (size_t i = 0; i < waveWeights_.size(); ++i)
            waveWeights_[i] = static_cast<int>(i) == target_.waveform ? 1.0f : 0.0f;
    }
}

uint32_t PolySynth::framesFor(float milliseconds) const noexcept {
    return std::max(1u, static_cast<uint32_t>(std::ceil(static_cast<double>(milliseconds) * 0.001 * sampleRate_)));
}

uint64_t PolySynth::nextOrder() noexcept {
    if (order_ == std::numeric_limits<uint64_t>::max()) {
        // Compact at most eight ranks without allocation or a wrapping clock.
        std::array<size_t, capacity> indices{};
        for (size_t i = 0; i < capacity; ++i) indices[i] = i;
        std::sort(indices.begin(), indices.end(), [this](size_t a, size_t b) {
            return voices_[a].order < voices_[b].order;
        });
        for (size_t rank = 0; rank < capacity; ++rank) voices_[indices[rank]].order = rank + 1;
        order_ = capacity;
    }
    return ++order_;
}

void PolySynth::beginStage(Voice& voice, Stage stage) noexcept {
    voice.stage = stage;
    switch (stage) {
    case Stage::Attack:
        voice.remaining = framesFor(target_.attackMs);
        voice.envelopeTarget = 1;
        break;
    case Stage::Decay:
        voice.remaining = framesFor(target_.decayMs);
        voice.envelopeTarget = target_.sustain;
        break;
    case Stage::Release:
        voice.remaining = framesFor(target_.releaseMs);
        voice.envelopeTarget = 0;
        break;
    case Stage::Sustain:
    case Stage::Idle:
        voice.remaining = 0;
        return;
    }
    voice.envelopeStep = (static_cast<double>(voice.envelopeTarget) - voice.envelope) /
                         static_cast<double>(voice.remaining);
}

void PolySynth::advanceEnvelope(Voice& voice) noexcept {
    if (voice.stage == Stage::Sustain) {
        voice.envelope = approach(voice.envelope, current_.sustain, smoothing_);
    } else if (voice.remaining > 0) {
        --voice.remaining;
        // Interpolate from the captured segment instead of accumulating Float32
        // steps: an eight-second release at 192 kHz must not drift below zero.
        voice.envelope = static_cast<float>(static_cast<double>(voice.envelopeTarget) -
                                           voice.envelopeStep * voice.remaining);
        if (voice.remaining == 0) {
            voice.envelope = voice.envelopeTarget;
            if (voice.stage == Stage::Attack) beginStage(voice, Stage::Decay);
            else if (voice.stage == Stage::Decay) beginStage(voice, Stage::Sustain);
            else {
                voice.stage = Stage::Idle;
                voice.note = -1;
                voice.integrator1 = voice.integrator2 = 0;
            }
        }
    }
}

void PolySynth::noteOn(uint8_t note, uint8_t velocity) noexcept {
    if (note > 127 || velocity > 127) return;
    if (velocity == 0) { noteOff(note); return; }
    Voice* selected = nullptr;
    for (auto& voice : voices_)
        if (voice.note == note && voice.stage != Stage::Idle) { selected = &voice; break; }
    const bool retrigger = selected != nullptr;
    if (!selected) {
        for (auto& voice : voices_)
            if (voice.stage == Stage::Idle && voice.tailRemaining == 0) { selected = &voice; break; }
    }
    if (!selected) {
        // Prefer the oldest release tail, then the oldest sounding gate.
        for (auto& voice : voices_) {
            if (voice.stage != Stage::Release) continue;
            if (!selected || voice.order < selected->order) selected = &voice;
        }
        if (!selected) {
            selected = &voices_.front();
            for (auto& voice : voices_) if (voice.order < selected->order) selected = &voice;
        }
        if (stolen_ != std::numeric_limits<uint64_t>::max()) ++stolen_;
    }
    auto& voice = *selected;
    if (!retrigger) {
        const double previousFrequency = voice.frequency;
        const bool reused = voice.stage != Stage::Idle;
        const float tail = reused ? voice.lastOutput : 0;
        voice = Voice{};
        voice.tail = tail;
        voice.tailRemaining = tail == 0 ? 0 : stealFadeFrames_;
        voice.noteHz = 440 * std::exp2((static_cast<double>(note) - 69) / 12);
        voice.frequency = reused && current_.glideMs > 0 ? previousFrequency :
                          voice.noteHz * std::exp2(static_cast<double>(current_.tuneSemitones + bend_) / 12);
        voice.velocity = static_cast<float>(velocity) / 127;
    }
    voice.note = note;
    voice.pressed = true;
    voice.sustained = false;
    voice.order = nextOrder();
    voice.targetVelocity = static_cast<float>(velocity) / 127;
    beginStage(voice, Stage::Attack); // Retrigger from current amplitude/phase.
}

void PolySynth::release(Voice& voice) noexcept {
    voice.sustained = false;
    if (voice.stage != Stage::Idle && voice.stage != Stage::Release) beginStage(voice, Stage::Release);
}

void PolySynth::noteOff(uint8_t note) noexcept {
    for (auto& voice : voices_) {
        if (voice.note != note || !voice.pressed) continue;
        voice.pressed = false;
        if (sustain_) voice.sustained = true;
        else release(voice);
    }
}

void PolySynth::setSustain(bool enabled) noexcept {
    sustain_ = enabled;
    if (!enabled)
        for (auto& voice : voices_) if (!voice.pressed && voice.sustained) release(voice);
}

void PolySynth::setPitchBend(float semitones) noexcept {
    targetBend_ = bounded(semitones, -2, 2, targetBend_);
    if (activeVoices() == 0) bend_ = targetBend_;
}

void PolySynth::allNotesOff() noexcept {
    for (auto& voice : voices_) {
        if (!voice.pressed) continue;
        voice.pressed = false;
        if (sustain_) voice.sustained = true;
        else release(voice);
    }
}

void PolySynth::panic() noexcept {
    voices_.fill(Voice{});
    sustain_ = false;
}

void PolySynth::smoothParameters() noexcept {
    current_.cutoffHz = approach(current_.cutoffHz, target_.cutoffHz, smoothing_);
    current_.resonance = approach(current_.resonance, target_.resonance, smoothing_);
    current_.envelopeMod = approach(current_.envelopeMod, target_.envelopeMod, smoothing_);
    current_.sustain = approach(current_.sustain, target_.sustain, smoothing_);
    current_.glideMs = approach(current_.glideMs, target_.glideMs, smoothing_);
    current_.drive = approach(current_.drive, target_.drive, smoothing_);
    current_.tuneSemitones = approach(current_.tuneSemitones, target_.tuneSemitones, smoothing_);
    bend_ = approach(bend_, targetBend_, smoothing_);
    if (waveRemaining_ > 0) {
        --waveRemaining_;
        for (size_t i = 0; i < waveWeights_.size(); ++i)
            waveWeights_[i] = waveRemaining_ == 0 ? (static_cast<int>(i) == target_.waveform ? 1.0f : 0.0f) :
                              waveWeights_[i] + waveSteps_[i];
    }
}

float PolySynth::renderVoice(Voice& voice, double pitchMultiplier, double glideCoefficient) noexcept {
    float output = 0;
    if (voice.stage != Stage::Idle) {
        advanceEnvelope(voice);
        voice.velocity = approach(voice.velocity, voice.targetVelocity, smoothing_);
        const double targetHz = std::min(sampleRate_ * 0.45, voice.noteHz * pitchMultiplier);
        voice.frequency += glideCoefficient * (targetHz - voice.frequency);
        const double step = std::clamp(voice.frequency / sampleRate_, 1e-6, 0.45);
        const double p = voice.phase;
        double oscillator = 0;
        if (waveWeights_[0] != 0) oscillator += waveWeights_[0] * (2 * p - 1 - blep(p, step));
        if (waveWeights_[1] != 0) {
            const double halfPhase = p < 0.5 ? p + 0.5 : p - 0.5;
            oscillator += waveWeights_[1] * ((p < 0.5 ? 1 : -1) + blep(p, step) - blep(halfPhase, step));
        }
        if (waveWeights_[2] != 0) oscillator += waveWeights_[2] * (1 - 4 * std::abs(p - 0.5));
        if (waveWeights_[3] != 0) oscillator += waveWeights_[3] * std::sin(2 * pi * p);
        voice.phase += step;
        if (voice.phase >= 1) voice.phase -= 1;

        const double drive = 1 + 8 * current_.drive;
        const double input = std::tanh(oscillator * drive) / std::tanh(drive);
        const double cutoff = std::clamp(static_cast<double>(current_.cutoffHz) *
            (1 + 4 * current_.envelopeMod * voice.envelope), 20.0, sampleRate_ * 0.45);
        // Topology-preserving state-variable lowpass, bounded below Nyquist.
        const double g = std::tan(pi * cutoff / sampleRate_);
        const double damping = 2 - 3 * current_.resonance; // 2 .. 0.2.
        const double a = 1 / (1 + g * (g + damping));
        const double band = a * (voice.integrator1 + g * (input - voice.integrator2));
        const double low = voice.integrator2 + g * band;
        voice.integrator1 = 2 * band - voice.integrator1;
        voice.integrator2 = 2 * low - voice.integrator2;
        // Saturation bounds every voice before fixed summation headroom. The
        // amplitude envelope follows the filter, so release ends at exact zero.
        output = static_cast<float>(std::tanh(low)) * voice.envelope * voice.velocity;
    }
    if (voice.tailRemaining > 0) {
        // A stolen voice leaves a 3 ms residual ramp, not an extra oscillator.
        // This avoids discarding a nonzero sample at the replacement boundary.
        const float weight = static_cast<float>(voice.tailRemaining) / static_cast<float>(stealFadeFrames_);
        output = voice.tail * weight + output * (1 - weight);
        --voice.tailRemaining;
    }
    voice.lastOutput = output;
    return output;
}

float PolySynth::process() noexcept {
    smoothParameters();
    const double pitchMultiplier = std::exp2(static_cast<double>(current_.tuneSemitones + bend_) / 12);
    const double glideCoefficient = current_.glideMs < 0.001f ? 1 :
        1 - std::exp(-1 / (sampleRate_ * 0.001 * current_.glideMs));
    float sum = 0;
    for (auto& voice : voices_) sum += renderVoice(voice, pitchMultiplier, glideCoefficient);
    return sum * 0.25f; // Fixed scaling: releasing one voice cannot pump another.
}

std::array<VoicePitch, PolySynth::capacity> PolySynth::voicePitches() const noexcept {
    std::array<VoicePitch, capacity> result{};
    for (size_t i = 0; i < capacity; ++i)
        if (voices_[i].stage != Stage::Idle)
            result[i] = {voices_[i].note, voices_[i].stage == Stage::Release};
    return result;
}

uint32_t PolySynth::activeVoices() const noexcept {
    uint32_t count = 0;
    for (const auto& voice : voices_) if (voice.stage != Stage::Idle || voice.tailRemaining > 0) ++count;
    return count;
}

uint64_t PolySynth::stolenVoices() const noexcept { return stolen_; }

int PolySynth::activeNote() const noexcept {
    int note = -1;
    uint64_t newest = 0;
    for (const auto& voice : voices_)
        if ((voice.pressed || voice.sustained) && voice.order > newest) {
            newest = voice.order;
            note = voice.note;
        }
    return note;
}

bool PolySynth::amplitudeActive() const noexcept {
    for (const auto& voice : voices_) if (voice.envelope > 0 || voice.tailRemaining > 0) return true;
    return false;
}

} // namespace mam::live
