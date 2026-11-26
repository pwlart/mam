#include "HardwareCli.hpp"

#include <charconv>
#include <cmath>
#include <ostream>
#include <stdexcept>
#include <string>
#include <system_error>

namespace mam::hardware {
namespace {
constexpr std::string_view usage =
    "Read-only hardware diagnostics (no audio playback or MIDI transmission):\n"
    "  mam hardware list\n"
    "  mam hardware midi-monitor --source-id ID --seconds SECONDS\n"
    "  mam hardware --help\n"
    "list emits JSON; midi-monitor emits JSON Lines to stdout.\n"
    "Select a nonzero signed CoreMIDI source unique_id from list.\n"
    "SECONDS must be finite, between 1 and 300 (capture duration).\n"
    "The monitor reports incoming MIDI only; it does not play MAM instruments.\n";

bool help(std::string_view arg) { return arg == "--help" || arg == "-h"; }
}

HardwareOptions parseHardwareOptions(std::span<const std::string_view> args) {
    if (args.empty() || (args.size() == 1 && help(args[0]))) return {};
    if (args[0] == "list") {
        if (args.size() == 2 && help(args[1])) return {};
        if (args.size() != 1) throw std::invalid_argument("hardware list takes no options");
        return {HardwareAction::List, 0, 0};
    }
    if (args[0] != "midi-monitor")
        throw std::invalid_argument("Unknown hardware command: " + std::string(args[0]));
    if (args.size() == 2 && help(args[1])) return {};
    HardwareOptions result{HardwareAction::MidiMonitor, 0, 0};
    bool hasSource = false;
    bool hasSeconds = false;
    for (size_t index = 1; index < args.size(); index += 2) {
        const auto option = args[index];
        if (option != "--source-id" && option != "--seconds")
            throw std::invalid_argument("Unknown MIDI monitor option: " + std::string(option));
        if (index + 1 >= args.size())
            throw std::invalid_argument("Missing value for " + std::string(option));
        const auto value = args[index + 1];
        if (option == "--source-id") {
            if (hasSource) throw std::invalid_argument("Duplicate --source-id");
            hasSource = true;
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result.sourceUniqueId);
            if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || result.sourceUniqueId == 0)
                throw std::invalid_argument("--source-id requires a nonzero signed 32-bit integer");
        } else {
            if (hasSeconds) throw std::invalid_argument("Duplicate --seconds");
            hasSeconds = true;
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result.seconds);
            if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() ||
                !std::isfinite(result.seconds) || result.seconds < 1.0 || result.seconds > 300.0)
                throw std::invalid_argument("--seconds requires a finite number between 1 and 300");
        }
    }
    if (!hasSource || !hasSeconds)
        throw std::invalid_argument("midi-monitor requires both --source-id and --seconds");
    return result;
}

int runHardwareCommand(std::span<const std::string_view> args,
                       const HardwareServices& services,
                       std::ostream& output, std::ostream& diagnostics) {
    HardwareOptions options;
    try {
        options = parseHardwareOptions(args);
    } catch (const std::invalid_argument& error) {
        diagnostics << "Hardware command: " << error.what() << '\n' << usage;
        return 2;
    }
    try {
        if (options.action == HardwareAction::Help) {
            output << usage;
            return output ? 0 : 1;
        }
        if (options.action == HardwareAction::MidiMonitor)
            return services.monitor(options.sourceUniqueId, options.seconds, output, diagnostics);
        auto audio = services.audioDevices();
        auto midi = services.midiDevices();
        const bool complete = audio.value("status", std::string()) == "ok" &&
                              midi.value("status", std::string()) == "ok";
        nlohmann::json report{{"schema_version", 1}, {"command", "hardware.list"},
                              {"status", complete ? "ok" : "partial"},
                              {"audio", std::move(audio)}, {"midi", std::move(midi)}};
        output << report.dump(2) << '\n';
        return complete && output ? 0 : 1;
    } catch (const std::exception& error) {
        diagnostics << "Hardware command failed: " << error.what() << '\n';
        return 1;
    }
}
} // namespace mam::hardware
