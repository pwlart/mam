#pragma once

#include "LiveMidiControlMap.hpp"
#include <cstdint>

namespace mam::live {

// A deliberate, short keyboard session. IDs come from current hardware inventory;
// there is no implicit source/output selection or device-setting mutation.
struct LiveMidiOptions {
    int32_t sourceUniqueId = 0;
    uint32_t outputDeviceId = 0;
    double seconds = 60.0;
    uint8_t channel = 1;
    float gainDb = -18.0f;
    LiveMidiControlMap controls;
};

} // namespace mam::live
