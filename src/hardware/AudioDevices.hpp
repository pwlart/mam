#pragma once

#include <nlohmann/json.hpp>

namespace mam::hardware {

// Reads CoreAudio hardware properties without opening an AudioUnit, starting
// playback/capture or changing device settings. Empty discovery is valid.
nlohmann::json discoverAudioDevices();

} // namespace mam::hardware
