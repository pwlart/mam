#include "MidiReport.hpp"
#include "MidiDecoder.hpp"

#include <stdexcept>

namespace mam::hardware {
nlohmann::json describeMidiMessage(const MidiMessage& message) {
    using Json = nlohmann::json;
    if (message.status < 0x80 || message.size == 0 || message.size > 3)
        throw std::invalid_argument("Invalid decoded MIDI message");
    Json result = {{"packet_host_time_ticks", message.hostTime}, {"status_byte", message.status},
                   {"raw_bytes", Json::array({message.status})}};
    for (uint8_t index = 1; index < message.size; ++index)
        result["raw_bytes"].push_back(index == 1 ? message.data1 : message.data2);
    if (message.status < 0xf0) result["channel"] = (message.status & 0x0f) + 1;
    switch (message.status & 0xf0) {
        case 0x80:
        case 0x90:
            result["type"] = ((message.status & 0xf0) == 0x80 || message.data2 == 0) ? "note_off" : "note_on";
            result["note"] = message.data1; result["velocity"] = message.data2;
            result["zero_velocity_note_on"] = (message.status & 0xf0) == 0x90 && message.data2 == 0;
            break;
        case 0xa0: result["type"] = "poly_pressure"; result["note"] = message.data1; result["pressure"] = message.data2; break;
        case 0xb0: result["type"] = "control_change"; result["controller"] = message.data1; result["value"] = message.data2; break;
        case 0xc0: result["type"] = "program_change"; result["program"] = message.data1; break;
        case 0xd0: result["type"] = "channel_pressure"; result["pressure"] = message.data1; break;
        case 0xe0: {
            const auto value = static_cast<uint16_t>(message.data1 | (static_cast<uint16_t>(message.data2) << 7));
            result["type"] = "pitch_bend"; result["value_14bit"] = value;
            result["signed_value"] = static_cast<int>(value) - 8192;
            break;
        }
        default:
            switch (message.status) {
                case 0xf1: result["type"] = "time_code_quarter_frame"; break;
                case 0xf2: result["type"] = "song_position"; break;
                case 0xf3: result["type"] = "song_select"; break;
                case 0xf6: result["type"] = "tune_request"; break;
                case 0xf8: result["type"] = "clock"; break;
                case 0xfa: result["type"] = "start"; break;
                case 0xfb: result["type"] = "continue"; break;
                case 0xfc: result["type"] = "stop"; break;
                case 0xfe: result["type"] = "active_sensing"; break;
                case 0xff: result["type"] = "reset"; break;
                default: result["type"] = "system_message"; break;
            }
    }
    return result;
}

} // namespace mam::hardware
