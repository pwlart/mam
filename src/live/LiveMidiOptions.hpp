#pragma once

#include "LiveMidiControlMap.hpp"
#include "LiveParameters.hpp"
#include <array>
#include <cstdint>
#include <optional>
#include <string>

namespace mam::live {

// An explicitly routed keyboard session. IDs come from current hardware inventory;
// there is no implicit source/output selection or device-setting mutation.
// The controller accepts seconds=0 until stopped; CLI parsing requires 1..300.
struct LiveMidiOptions {
    int32_t sourceUniqueId = 0;
    uint32_t outputDeviceId = 0;
    double seconds = 60.0;
    uint8_t channel = 1;
    float gainDb = -18.0f;
    LiveMidiControlMap controls;
    // Optional stable identity supplied by persistent GUI selections.
    std::string outputDeviceUid;
    // Optional preset: cutoff Hz, resonance, envelope modulation. Applied
    // after preparation and before activation, never inferred from UI defaults.
    std::optional<std::array<float, 3>> initialParameters;
    // Instrument selection is fixed for a session. Full console presets are
    // validated before device access; unused controls must keep their defaults.
    LiveInstrument instrument = LiveInstrument::Acid;
    std::optional<std::array<float, liveParameterCount>> initialSoundParameters;
    // Console debugging captures generated output only, never an input device.
    bool captureOutput = false;
};

} // namespace mam::live
