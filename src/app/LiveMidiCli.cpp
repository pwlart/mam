#include "LiveMidiCli.hpp"

#include <charconv>
#include <cmath>
#include <ostream>
#include <stdexcept>
#include <string>
#include <system_error>

namespace mam::app {
namespace {
constexpr std::string_view usage =
    "Live MIDI playing (produces audio; no MIDI transmission):\n"
    "  mam live midi --source-id ID --output-device-id ID --seconds SECONDS\n"
    "                [--channel 1..16] [--gain-db -60..-6]\n"
    "                [--cutoff-cc CC] [--resonance-cc CC] [--env-mod-cc CC]\n"
    "  mam live --help\n"
    "Choose both IDs from mam hardware list; there is no default-device fallback.\n"
    "--source-id: nonzero signed 32-bit MIDI source unique_id.\n"
    "--output-device-id: nonzero unsigned 32-bit audio device id.\n"
    "SECONDS is required and must be finite, between 1 and 300.\n"
    "Defaults: MIDI channel 1, output gain -18 dB. Start with low speaker/headphone volume.\n"
    "Control defaults: cutoff CC74, resonance CC71, filter-envelope amount CC1.\n"
    "Control routes must be distinct integers 0..119, excluding sustain CC64.\n"
    "A reassigned control replaces its original route; sustain and panic/reset controls stay fixed.\n"
    "A monophonic acid voice plays through stereo output at the current hardware rate.\n"
    "Hardware rate/buffer/default-device settings are not changed.\n"
    "Input is applied in bounded batches at audio block boundaries, not sample-accurate MIDI timing.\n"
    "Ctrl-C stops playback. JSON Lines report startup and completion.\n";

bool isHelp(std::string_view arg) { return arg == "--help" || arg == "-h"; }

template<class T>
bool parseNumber(std::string_view text, T& value) {
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size();
}
}

LiveMidiCommand parseLiveMidiOptions(std::span<const std::string_view> args) {
    if (args.empty() || (args.size() == 1 && isHelp(args[0]))) return {};
    if (args[0] != "midi")
        throw std::invalid_argument("Unknown live command: " + std::string(args[0]));
    if (args.size() == 2 && isHelp(args[1])) return {};

    LiveMidiCommand result;
    result.help = false;
    unsigned seen = 0;
    for (size_t index = 1; index < args.size(); index += 2) {
        const auto option = args[index];
        unsigned flag = 0;
        if (option == "--source-id") flag = 1;
        else if (option == "--output-device-id") flag = 2;
        else if (option == "--seconds") flag = 4;
        else if (option == "--channel") flag = 8;
        else if (option == "--gain-db") flag = 16;
        else if (option == "--cutoff-cc") flag = 32;
        else if (option == "--resonance-cc") flag = 64;
        else if (option == "--env-mod-cc") flag = 128;
        else throw std::invalid_argument("Unknown live MIDI option: " + std::string(option));
        if (seen & flag) throw std::invalid_argument("Duplicate " + std::string(option));
        seen |= flag;
        if (index + 1 >= args.size())
            throw std::invalid_argument("Missing value for " + std::string(option));
        const auto value = args[index + 1];
        auto& options = result.options;
        if (flag == 1) {
            if (!parseNumber(value, options.sourceUniqueId) || options.sourceUniqueId == 0)
                throw std::invalid_argument("--source-id requires a nonzero signed 32-bit integer");
        } else if (flag == 2) {
            if (!parseNumber(value, options.outputDeviceId) || options.outputDeviceId == 0)
                throw std::invalid_argument("--output-device-id requires a nonzero unsigned 32-bit integer");
        } else if (flag == 4) {
            if (!parseNumber(value, options.seconds) || !std::isfinite(options.seconds) ||
                options.seconds < 1.0 || options.seconds > 300.0)
                throw std::invalid_argument("--seconds requires a finite number between 1 and 300");
        } else if (flag == 8) {
            unsigned channel = 0;
            if (!parseNumber(value, channel) || channel < 1 || channel > 16)
                throw std::invalid_argument("--channel requires an integer between 1 and 16");
            options.channel = static_cast<uint8_t>(channel);
        } else if (flag == 16) {
            double gainDb = 0;
            if (!parseNumber(value, gainDb) || !std::isfinite(gainDb) ||
                gainDb < -60.0 || gainDb > -6.0)
                throw std::invalid_argument("--gain-db requires a finite number between -60 and -6");
            options.gainDb = static_cast<float>(gainDb);
        } else {
            unsigned controller = 0;
            if (!parseNumber(value, controller) || controller > 119 || controller == 64)
                throw std::invalid_argument(std::string(option) +
                    " requires an integer between 0 and 119, excluding sustain CC64");
            const auto cc = static_cast<uint8_t>(controller);
            if (flag == 32) options.controls.cutoff = cc;
            else if (flag == 64) options.controls.resonance = cc;
            else options.controls.envMod = cc;
        }
    }
    if ((seen & 7) != 7)
        throw std::invalid_argument("live midi requires --source-id, --output-device-id and --seconds");
    // Validate the final map so callers can swap routes without a transient collision.
    if (!result.options.controls.valid())
        throw std::invalid_argument("Live MIDI CC routes must be distinct, in 0..119, and exclude sustain CC64");
    return result;
}

int runLiveMidiCommand(std::span<const std::string_view> args,
                       const LiveMidiService& service,
                       std::ostream& output, std::ostream& diagnostics) {
    LiveMidiCommand command;
    try {
        command = parseLiveMidiOptions(args);
    } catch (const std::invalid_argument& error) {
        diagnostics << "Live MIDI command: " << error.what() << '\n' << usage;
        return 2;
    }
    try {
        if (!output) return 1;
        if (command.help) {
            output << usage;
            return output ? 0 : 1;
        }
        const int result = service(command.options, output, diagnostics);
        return output ? result : 1;
    } catch (const std::exception& error) {
        diagnostics << "Live MIDI command failed: " << error.what() << '\n';
        return 1;
    }
}

} // namespace mam::app
