#include "hardware/MidiDecoder.hpp"
#include <doctest/doctest.h>
#include <array>
#include <cstddef>
#include <initializer_list>

using mam::hardware::MidiDecoder;
using mam::hardware::MidiMessage;

namespace {
struct Capture {
    std::array<MidiMessage, 64> messages{};
    size_t size = 0;
    bool overflow = false;
    static void accept(void* context, const MidiMessage& message) noexcept {
        auto& capture = *static_cast<Capture*>(context);
        if (capture.size == capture.messages.size()) capture.overflow = true;
        else capture.messages[capture.size++] = message;
    }
};

void feed(MidiDecoder& decoder, Capture& capture, std::initializer_list<uint8_t> bytes,
          uint64_t time = 100) {
    decoder.feed({bytes.begin(), bytes.size()}, time, &Capture::accept, &capture);
}

void check(const MidiMessage& message, uint8_t status, uint8_t first,
           uint8_t second, uint8_t size, uint64_t time = 100) {
    CHECK(message.status == status);
    CHECK(message.data1 == first);
    CHECK(message.data2 == second);
    CHECK(message.size == size);
    CHECK(message.hostTime == time);
}
}

TEST_CASE("MIDI decoder preserves channel voice bytes including channel and pressure types") {
    MidiDecoder decoder;
    Capture capture;
    feed(decoder, capture, {0x8f, 60, 32, 0x90, 61, 100, 0xa1, 62, 12, 0xb2, 74, 99,
                            0xc3, 42, 0xd4, 87, 0xe5, 0, 64});
    REQUIRE(capture.size == 7);
    check(capture.messages[0], 0x8f, 60, 32, 3);
    check(capture.messages[1], 0x90, 61, 100, 3);
    check(capture.messages[2], 0xa1, 62, 12, 3);
    check(capture.messages[3], 0xb2, 74, 99, 3);
    check(capture.messages[4], 0xc3, 42, 0, 2);
    check(capture.messages[5], 0xd4, 87, 0, 2);
    check(capture.messages[6], 0xe5, 0, 64, 3);
    CHECK(decoder.stats().malformedBytes == 0);
}

TEST_CASE("MIDI decoder carries a partial message across packets with the original timestamp") {
    MidiDecoder decoder;
    Capture capture;
    feed(decoder, capture, {0x92}, 10);
    feed(decoder, capture, {}, 15);
    feed(decoder, capture, {64}, 20);
    CHECK(capture.size == 0);
    feed(decoder, capture, {127}, 30);
    REQUIRE(capture.size == 1);
    check(capture.messages[0], 0x92, 64, 127, 3, 10);
}

TEST_CASE("MIDI running status begins at the first data byte of each message") {
    MidiDecoder decoder;
    Capture capture;
    feed(decoder, capture, {0x91, 60, 70, 61}, 10);
    feed(decoder, capture, {71, 62, 72}, 20);
    REQUIRE(capture.size == 3);
    check(capture.messages[0], 0x91, 60, 70, 3, 10);
    check(capture.messages[1], 0x91, 61, 71, 3, 10);
    check(capture.messages[2], 0x91, 62, 72, 3, 20);
}

TEST_CASE("MIDI running status handles one-data-byte program and channel pressure messages") {
    MidiDecoder decoder;
    Capture capture;
    feed(decoder, capture, {0xc7, 1, 2, 3, 0xd7, 4, 5});
    REQUIRE(capture.size == 5);
    check(capture.messages[0], 0xc7, 1, 0, 2);
    check(capture.messages[1], 0xc7, 2, 0, 2);
    check(capture.messages[2], 0xc7, 3, 0, 2);
    check(capture.messages[3], 0xd7, 4, 0, 2);
    check(capture.messages[4], 0xd7, 5, 0, 2);
}

TEST_CASE("MIDI realtime messages interleave without disturbing partial messages or running status") {
    MidiDecoder decoder;
    Capture capture;
    feed(decoder, capture, {0x90, 60, 0xf8}, 10);
    feed(decoder, capture, {100, 0xfa, 61, 0xfb, 0xfc, 0xfe, 0xff, 99}, 20);
    REQUIRE(capture.size == 8);
    check(capture.messages[0], 0xf8, 0, 0, 1, 10);
    check(capture.messages[1], 0x90, 60, 100, 3, 10);
    const std::array<uint8_t, 5> statuses{0xfa, 0xfb, 0xfc, 0xfe, 0xff};
    for (size_t index = 0; index < statuses.size(); ++index)
        check(capture.messages[index + 2], statuses[index], 0, 0, 1, 20);
    check(capture.messages[7], 0x90, 61, 99, 3, 20);
}

TEST_CASE("MIDI system common lengths are explicit and cancel channel running status") {
    MidiDecoder decoder;
    Capture capture;
    feed(decoder, capture, {0x90, 60, 100, 0xf1, 7, 61, 62, 0xf2, 1, 2, 0xf3, 3, 0xf6});
    REQUIRE(capture.size == 5);
    check(capture.messages[1], 0xf1, 7, 0, 2);
    check(capture.messages[2], 0xf2, 1, 2, 3);
    check(capture.messages[3], 0xf3, 3, 0, 2);
    check(capture.messages[4], 0xf6, 0, 0, 1);
    CHECK(decoder.stats().malformedBytes == 2);
}

TEST_CASE("MIDI SysEx payload is counted but never emitted and realtime remains visible") {
    MidiDecoder decoder;
    Capture capture;
    feed(decoder, capture, {0x90, 60, 100, 0xf0, 0x7d, 1, 0xf8}, 10);
    feed(decoder, capture, {2, 3, 0xfe, 0xf7, 61, 99}, 20);
    REQUIRE(capture.size == 3);
    check(capture.messages[0], 0x90, 60, 100, 3, 10);
    check(capture.messages[1], 0xf8, 0, 0, 1, 10);
    check(capture.messages[2], 0xfe, 0, 0, 1, 20);
    CHECK(decoder.stats().ignoredSysExBytes == 6);
    CHECK(decoder.stats().malformedBytes == 2);
}

TEST_CASE("MIDI undefined statuses and orphan bytes are counted without false messages") {
    MidiDecoder decoder;
    Capture capture;
    feed(decoder, capture, {1, 2, 0xf7, 0x90, 60, 0xf9, 0xfd, 100, 0xf4, 61, 99, 0xf5});
    REQUIRE(capture.size == 1);
    check(capture.messages[0], 0x90, 60, 100, 3);
    CHECK(decoder.stats().malformedBytes == 9);
}

TEST_CASE("MIDI new statuses replace incomplete messages and interrupt unterminated SysEx") {
    MidiDecoder decoder;
    Capture capture;
    feed(decoder, capture, {0x90, 60, 0xb0, 74, 99, 0xf0, 0x7d, 1, 0xd1, 40});
    REQUIRE(capture.size == 2);
    check(capture.messages[0], 0xb0, 74, 99, 3);
    check(capture.messages[1], 0xd1, 40, 0, 2);
    CHECK(decoder.stats().interruptedMessages == 2);
    CHECK(decoder.stats().ignoredSysExBytes == 3);
}

TEST_CASE("MIDI reset drops partial and running state while preserving diagnostic counters") {
    MidiDecoder decoder;
    Capture capture;
    feed(decoder, capture, {1, 0x90, 60});
    decoder.reset();
    feed(decoder, capture, {100, 61, 99});
    CHECK(capture.size == 0);
    CHECK(decoder.stats().malformedBytes == 4);
    feed(decoder, capture, {0xf0, 0x7d});
    decoder.reset();
    feed(decoder, capture, {2, 0x80, 60, 0});
    REQUIRE(capture.size == 1);
    check(capture.messages[0], 0x80, 60, 0, 3);
    CHECK(decoder.stats().ignoredSysExBytes == 2);
    CHECK(decoder.stats().malformedBytes == 5);
}

TEST_CASE("MIDI packet boundaries do not change decoded message sequences") {
    constexpr std::array<uint8_t, 18> bytes{0x92, 60, 100, 61, 99, 0xf8,
        0xc3, 12, 13, 0xf0, 0x7d, 1, 0xf8, 0xf7, 0xd4, 99, 100, 0xf6};
    for (size_t split = 0; split <= bytes.size(); ++split) {
        CAPTURE(split);
        MidiDecoder decoder;
        Capture capture;
        decoder.feed(std::span(bytes).first(split), 100, &Capture::accept, &capture);
        decoder.feed(std::span(bytes).subspan(split), 100, &Capture::accept, &capture);
        REQUIRE(capture.size == 9);
        check(capture.messages[0], 0x92, 60, 100, 3);
        check(capture.messages[1], 0x92, 61, 99, 3);
        check(capture.messages[2], 0xf8, 0, 0, 1);
        check(capture.messages[3], 0xc3, 12, 0, 2);
        check(capture.messages[4], 0xc3, 13, 0, 2);
        check(capture.messages[5], 0xf8, 0, 0, 1);
        check(capture.messages[6], 0xd4, 99, 0, 2);
        check(capture.messages[7], 0xd4, 100, 0, 2);
        check(capture.messages[8], 0xf6, 0, 0, 1);
        CHECK_FALSE(capture.overflow);
    }
}

TEST_CASE("MIDI zero-velocity note-on retains its raw encoding for the reporting layer") {
    MidiDecoder decoder;
    Capture capture;
    feed(decoder, capture, {0x90, 60, 0});
    REQUIRE(capture.size == 1);
    check(capture.messages[0], 0x90, 60, 0, 3);
}

TEST_CASE("MIDI large SysEx streams keep bounded state and recover at their end") {
    MidiDecoder decoder;
    Capture capture;
    const std::array<uint8_t, 4096> payload{};
    feed(decoder, capture, {0xf0});
    for (size_t index = 0; index < 256; ++index)
        decoder.feed(payload, 100, &Capture::accept, &capture);
    feed(decoder, capture, {0xf7, 0x90, 64, 100});
    REQUIRE(capture.size == 1);
    check(capture.messages[0], 0x90, 64, 100, 3);
    CHECK(decoder.stats().ignoredSysExBytes == 1048578);
    CHECK_FALSE(capture.overflow);
}
