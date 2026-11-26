#pragma once

#include <cstdint>
#include <functional>
#include <iosfwd>
#include <span>
#include <string_view>
#include <nlohmann/json.hpp>

namespace mam::hardware {

enum class HardwareAction { Help, List, MidiMonitor };
struct HardwareOptions {
    HardwareAction action = HardwareAction::Help;
    int32_t sourceUniqueId = 0;
    double seconds = 0;
};

// Parsing and dispatch are independent of CoreAudio/CoreMIDI. Injected services
// let regressions prove malformed/help requests never activate a device client.
struct HardwareServices {
    std::function<nlohmann::json()> audioDevices;
    std::function<nlohmann::json()> midiDevices;
    std::function<int(int32_t, double, std::ostream&, std::ostream&)> monitor;
};

HardwareOptions parseHardwareOptions(std::span<const std::string_view> args);
int runHardwareCommand(std::span<const std::string_view> args,
                       const HardwareServices& services,
                       std::ostream& output, std::ostream& diagnostics);

} // namespace mam::hardware
