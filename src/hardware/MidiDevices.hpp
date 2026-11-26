#pragma once

#include <cstdint>
#include <iosfwd>
#include <nlohmann/json.hpp>

namespace mam::hardware {

// These one-shot control-thread operations never transmit MIDI or open audio.
nlohmann::json discoverMidiDevices();
int monitorMidi(int32_t sourceUniqueId, double seconds,
                std::ostream& output, std::ostream& diagnostics);

} // namespace mam::hardware
