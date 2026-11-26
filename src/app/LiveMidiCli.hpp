#pragma once

#include "../live/LiveMidiOptions.hpp"

#include <functional>
#include <iosfwd>
#include <span>
#include <string_view>

namespace mam::app {

struct LiveMidiCommand {
    bool help = true;
    mam::live::LiveMidiOptions options;
};

// No platform service is entered until the complete argument set is validated.
using LiveMidiService = std::function<int(const mam::live::LiveMidiOptions&,
                                         std::ostream&, std::ostream&)>;

LiveMidiCommand parseLiveMidiOptions(std::span<const std::string_view> args);
int runLiveMidiCommand(std::span<const std::string_view> args,
                       const LiveMidiService& service,
                       std::ostream& output, std::ostream& diagnostics);

} // namespace mam::app
