#pragma once

#include <nlohmann/json.hpp>

namespace mam::hardware {
struct MidiMessage;

// Pure formatting of a decoded message; no device, clock, file or console I/O.
nlohmann::json describeMidiMessage(const MidiMessage& message);
} // namespace mam::hardware
