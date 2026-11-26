#pragma once

#include <cstdint>

namespace mam::live {

// Immutable for a playing session. CC64 and channel-mode messages retain their
// fixed sustain/safety behavior; custom routes replace, rather than alias, defaults.
struct LiveMidiControlMap {
    uint8_t cutoff = 74;
    uint8_t resonance = 71;
    uint8_t envMod = 1;

    constexpr bool valid() const noexcept {
        const auto routable = [](uint8_t cc) { return cc < 120 && cc != 64; };
        return routable(cutoff) && routable(resonance) && routable(envMod) &&
               cutoff != resonance && cutoff != envMod && resonance != envMod;
    }
};

} // namespace mam::live
