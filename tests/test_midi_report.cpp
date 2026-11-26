#include "hardware/MidiReport.hpp"
#include "hardware/MidiDecoder.hpp"
#include <doctest/doctest.h>
#include <array>
#include <stdexcept>

using mam::hardware::MidiMessage;
using mam::hardware::describeMidiMessage;

TEST_CASE("MIDI report normalizes zero velocity note-on and retains original bytes") {
    const auto on = describeMidiMessage(MidiMessage{120, 0x92, 60, 99, 3});
    CHECK(on["type"] == "note_on");
    CHECK(on["channel"] == 3);
    CHECK(on["note"] == 60);
    CHECK(on["velocity"] == 99);
    CHECK(on["packet_host_time_ticks"] == 120);
    CHECK(on["raw_bytes"] == nlohmann::json::array({0x92, 60, 99}));
    CHECK(on["zero_velocity_note_on"] == false);
    const auto zero = describeMidiMessage(MidiMessage{0, 0x92, 60, 0, 3});
    CHECK(zero["type"] == "note_off");
    CHECK(zero["zero_velocity_note_on"] == true);
    CHECK(zero["status_byte"] == 0x92);
    CHECK(zero["packet_host_time_ticks"] == 0);
    CHECK(zero["raw_bytes"] == nlohmann::json::array({0x92, 60, 0}));
    const auto off = describeMidiMessage(MidiMessage{130, 0x82, 60, 20, 3});
    CHECK(off["type"] == "note_off");
    CHECK(off["velocity"] == 20);
    CHECK(off["zero_velocity_note_on"] == false);
}

TEST_CASE("MIDI report distinguishes channel pressure poly pressure and controller values") {
    const auto channel = describeMidiMessage(MidiMessage{1, 0xdf, 77, 0, 2});
    CHECK(channel["type"] == "channel_pressure");
    CHECK(channel["channel"] == 16);
    CHECK(channel["pressure"] == 77);
    CHECK(channel["raw_bytes"] == nlohmann::json::array({0xdf, 77}));
    CHECK_FALSE(channel.contains("note"));
    const auto poly = describeMidiMessage(MidiMessage{1, 0xa0, 61, 55, 3});
    CHECK(poly["type"] == "poly_pressure");
    CHECK(poly["channel"] == 1);
    CHECK(poly["note"] == 61);
    CHECK(poly["pressure"] == 55);
    const auto knob = describeMidiMessage(MidiMessage{1, 0xb0, 74, 127, 3});
    CHECK(knob["type"] == "control_change");
    CHECK(knob["controller"] == 74);
    CHECK(knob["value"] == 127);
}

TEST_CASE("MIDI report pitch bend uses complete fourteen bit range and signed centre") {
    struct Expected { uint8_t low, high; int raw, signedValue; };
    for (const auto expected : std::array<Expected, 3>{{{0, 0, 0, -8192}, {0, 64, 8192, 0}, {127, 127, 16383, 8191}}}) {
        const auto pitch = describeMidiMessage(MidiMessage{17, 0xe0, expected.low, expected.high, 3});
        CHECK(pitch["type"] == "pitch_bend");
        CHECK(pitch["value_14bit"] == expected.raw);
        CHECK(pitch["signed_value"] == expected.signedValue);
    }
}

TEST_CASE("MIDI report preserves program numbers and system messages without channel fiction") {
    const auto program = describeMidiMessage(MidiMessage{7, 0xc9, 0, 0, 2});
    CHECK(program["type"] == "program_change");
    CHECK(program["program"] == 0);
    CHECK(program["channel"] == 10);
    CHECK(program["raw_bytes"] == nlohmann::json::array({0xc9, 0}));
    const auto clock = describeMidiMessage(MidiMessage{9, 0xf8, 0, 0, 1});
    CHECK(clock["type"] == "clock");
    CHECK(clock["raw_bytes"] == nlohmann::json::array({0xf8}));
    CHECK_FALSE(clock.contains("channel"));
    const auto position = describeMidiMessage(MidiMessage{11, 0xf2, 1, 2, 3});
    CHECK(position["type"] == "song_position");
    CHECK(position["raw_bytes"] == nlohmann::json::array({0xf2, 1, 2}));
    CHECK_FALSE(position.contains("channel"));
}

TEST_CASE("MIDI report rejects absent status and invalid decoded message sizes") {
    CHECK_THROWS_AS(describeMidiMessage(MidiMessage{0, 0x7f, 0, 0, 1}), std::invalid_argument);
    CHECK_THROWS_AS(describeMidiMessage(MidiMessage{0, 0x90, 1, 2, 0}), std::invalid_argument);
    CHECK_THROWS_AS(describeMidiMessage(MidiMessage{0, 0x90, 1, 2, 4}), std::invalid_argument);
}
