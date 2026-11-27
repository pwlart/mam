#pragma once

#include <cstdint>

namespace mam::live {

// Stable preset/control IDs. A renderer selects one instrument before start;
// changing its kind requires a stopped session, not an audio-thread rebuild.
enum class LiveInstrument : uint8_t { Acid = 0, Poly = 1 };

constexpr bool validLiveInstrument(LiveInstrument instrument) noexcept {
    return instrument == LiveInstrument::Acid || instrument == LiveInstrument::Poly;
}

} // namespace mam::live
