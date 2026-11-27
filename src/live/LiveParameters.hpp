#pragma once

#include "LiveInstrument.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <cmath>

namespace mam::live {

// Shared control-surface metadata. IDs are stable; values use the named units.
enum class LiveParameter : uint8_t {
    CutoffHz = 0, Resonance = 1, EnvelopeMod = 2, GainDb = 3,
    Waveform = 4, AttackMs = 5, DecayMs = 6, Sustain = 7,
    ReleaseMs = 8, GlideMs = 9, Drive = 10, TuneSemitones = 11
};
inline constexpr size_t liveParameterCount = 12;

struct LiveParameterInfo {
    LiveParameter id;
    const char* name;
    const char* unit;
    float minimum;
    float maximum;
    float defaultValue;
    bool logarithmic;
};

inline constexpr std::array<LiveParameterInfo, liveParameterCount> liveParameters{{
    {LiveParameter::CutoffHz, "Cutoff", "Hz", 80, 8000, 800, true},
    {LiveParameter::Resonance, "Resonance", "", 0, 0.6f, 0.3f, false},
    {LiveParameter::EnvelopeMod, "Envelope", "", 0, 1, 0.5f, false},
    {LiveParameter::GainDb, "Output", "dB", -60, -6, -18, false},
    {LiveParameter::Waveform, "Waveform", "", 0, 3, 0, false},
    {LiveParameter::AttackMs, "Attack", "ms", 1, 3000, 10, true},
    {LiveParameter::DecayMs, "Decay", "ms", 5, 5000, 250, true},
    {LiveParameter::Sustain, "Sustain", "", 0, 1, 0.7f, false},
    {LiveParameter::ReleaseMs, "Release", "ms", 5, 8000, 500, true},
    {LiveParameter::GlideMs, "Glide", "ms", 0, 500, 5, false},
    {LiveParameter::Drive, "Drive", "", 0, 1, 0.08f, false},
    {LiveParameter::TuneSemitones, "Tune", "semitones", -24, 24, 0, false}
}};

constexpr const LiveParameterInfo* parameterInfo(LiveParameter parameter) noexcept {
    const auto index = static_cast<size_t>(parameter);
    return index < liveParameters.size() ? &liveParameters[index] : nullptr;
}

inline bool validLiveParameter(LiveParameter parameter, float value) noexcept {
    const auto* info = parameterInfo(parameter);
    return info && std::isfinite(value) && value >= info->minimum && value <= info->maximum &&
        (parameter != LiveParameter::Waveform || value == std::floor(value));
}

constexpr bool parameterSupported(LiveInstrument instrument, LiveParameter parameter) noexcept {
    if (!validLiveInstrument(instrument) || !parameterInfo(parameter)) return false;
    if (instrument == LiveInstrument::Poly) return true;
    return parameter < LiveParameter::AttackMs || parameter > LiveParameter::ReleaseMs;
}

inline bool validLiveParameter(LiveInstrument instrument, LiveParameter parameter, float value) noexcept {
    return parameterSupported(instrument, parameter) && validLiveParameter(parameter, value) &&
        !(instrument == LiveInstrument::Acid && parameter == LiveParameter::Waveform && value > 1);
}

constexpr std::array<float, liveParameterCount> defaultLiveParameterValues() noexcept {
    std::array<float, liveParameterCount> values{};
    for (size_t index = 0; index < values.size(); ++index) values[index] = liveParameters[index].defaultValue;
    return values;
}

} // namespace mam::live
