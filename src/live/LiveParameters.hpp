#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cmath>

namespace mam::live {

// Shared control-surface metadata. IDs are stable; values use the named units.
enum class LiveParameter : uint8_t { CutoffHz = 0, Resonance = 1, EnvelopeMod = 2, GainDb = 3 };
inline constexpr size_t liveParameterCount = 4;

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
    {LiveParameter::GainDb, "Output", "dB", -60, -6, -18, false}
}};

constexpr const LiveParameterInfo* parameterInfo(LiveParameter parameter) noexcept {
    const auto index = static_cast<size_t>(parameter);
    return index < liveParameters.size() ? &liveParameters[index] : nullptr;
}

inline bool validLiveParameter(LiveParameter parameter, float value) noexcept {
    const auto* info = parameterInfo(parameter);
    return info && std::isfinite(value) && value >= info->minimum && value <= info->maximum;
}

} // namespace mam::live
