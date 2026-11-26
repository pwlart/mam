#pragma once

#include "LiveMidiOptions.hpp"
#include <iosfwd>

namespace mam::live {

// Synchronous CLI wrapper around LiveSessionController, with process SIGINT
// handling and preactivation/final JSON reports. GUI clients use the controller.
// Uses the explicitly selected MIDI
// source and audio output at its current nominal rate; never changes hardware
// rate/buffer/default-device settings and never sends MIDI. Platform calls may
// block; the steady-clock capture/watchdog is not a hard process timeout.
int runLiveMidi(const LiveMidiOptions& options,
                std::ostream& output, std::ostream& diagnostics);

} // namespace mam::live
