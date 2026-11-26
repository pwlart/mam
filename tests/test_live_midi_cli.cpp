#include "app/LiveMidiCli.hpp"

#include <doctest/doctest.h>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace mam::app;
using Args = std::vector<std::string_view>;

Args validArgs() {
    return {"midi", "--source-id", "-42", "--output-device-id", "148", "--seconds", "30"};
}

struct FakePlayback {
    int calls = 0;
    int result = 0;
    mam::live::LiveMidiOptions received;
    LiveMidiService service() {
        return [this](const mam::live::LiveMidiOptions& options, std::ostream& output, std::ostream&) {
            ++calls;
            received = options;
            output << "generated-service-result\n";
            return result;
        };
    }
};
}

TEST_CASE("live MIDI help never activates playback") {
    for (const Args& args : {Args{}, Args{"--help"}, Args{"-h"}, Args{"midi", "--help"}, Args{"midi", "-h"}}) {
        FakePlayback fake;
        std::ostringstream out, err;
        CHECK(runLiveMidiCommand(args, fake.service(), out, err) == 0);
        CHECK(fake.calls == 0);
        CHECK(out.str().find("produces audio") != std::string::npos);
        CHECK(out.str().find("--output-device-id") != std::string::npos);
        CHECK(out.str().find("not sample-accurate") != std::string::npos);
        CHECK(err.str().empty());
    }
}

TEST_CASE("live MIDI requires complete explicit selection before activation") {
    const std::vector<Args> invalid{
        {"play"}, {"--help", "midi"}, {"midi"},
        {"midi", "--source-id", "1", "--seconds", "2"},
        {"midi", "--output-device-id", "1", "--seconds", "2"},
        {"midi", "--source-id", "1", "--output-device-id", "2"},
        {"midi", "--source-id", "1", "--output-device-id", "2", "--seconds"},
        {"midi", "--source-id", "1", "--output-device-id", "2", "--seconds", "2", "extra"},
        {"midi", "--source-id", "1", "--output-device-id", "2", "--seconds", "2", "--device", "3"},
        {"midi", "--help", "--source-id", "1"},
        {"midi", "--source-id", "1", "--output-device-id", "2", "--seconds", "2", "--gain-db"}
    };
    for (const auto& args : invalid) {
        FakePlayback fake;
        std::ostringstream out, err;
        CHECK(runLiveMidiCommand(args, fake.service(), out, err) == 2);
        CHECK(fake.calls == 0);
        CHECK(out.str().empty());
        CHECK_FALSE(err.str().empty());
    }
    for (const std::string_view option : {"--source-id", "--output-device-id", "--seconds", "--channel", "--gain-db"}) {
        auto args = validArgs();
        args.insert(args.end(), {"--channel", "1", "--gain-db", "-18", option, "1"});
        FakePlayback fake;
        std::ostringstream out, err;
        CHECK(runLiveMidiCommand(args, fake.service(), out, err) == 2);
        CHECK(fake.calls == 0);
        CHECK(err.str().find("Duplicate") != std::string::npos);
    }
}

TEST_CASE("live MIDI refuses coerced and out-of-range integer selections") {
    for (const std::string_view value : {"0", "2147483648", "-2147483649", "1.5", "1x", " 1", "+1", ""}) {
        CAPTURE(value);
        auto args = validArgs(); args[2] = value;
        FakePlayback fake;
        std::ostringstream out, err;
        CHECK(runLiveMidiCommand(args, fake.service(), out, err) == 2);
        CHECK(fake.calls == 0);
    }
    for (const std::string_view value : {"0", "-1", "4294967296", "2.5", "2x", " 2", "+2", ""}) {
        CAPTURE(value);
        auto args = validArgs(); args[4] = value;
        FakePlayback fake;
        std::ostringstream out, err;
        CHECK(runLiveMidiCommand(args, fake.service(), out, err) == 2);
        CHECK(fake.calls == 0);
    }
    for (const std::string_view value : {"0", "-1", "17", "256", "4294967296", "1.0", "1e1", " 1", "+1", "1x", ""}) {
        CAPTURE(value);
        auto args = validArgs(); args.insert(args.end(), {"--channel", value});
        FakePlayback fake;
        std::ostringstream out, err;
        CHECK(runLiveMidiCommand(args, fake.service(), out, err) == 2);
        CHECK(fake.calls == 0);
    }
}

TEST_CASE("live MIDI refuses invalid durations and excessive or malformed gain") {
    for (const std::string_view value : {"0", "-1", "0.99", "300.01", "nan", "inf", "-inf", "1e999", "2x", " 2", "+2", ""}) {
        CAPTURE(value);
        auto args = validArgs(); args[6] = value;
        FakePlayback fake;
        std::ostringstream out, err;
        CHECK(runLiveMidiCommand(args, fake.service(), out, err) == 2);
        CHECK(fake.calls == 0);
    }
    for (const std::string_view value : {"0", "-5.99", "-60.01", "-5.99999999", "-60.0000001", "nan", "inf", "-inf", "1e999", "-18x", " -18", "+18", ""}) {
        CAPTURE(value);
        auto args = validArgs(); args.insert(args.end(), {"--gain-db", value});
        FakePlayback fake;
        std::ostringstream out, err;
        CHECK(runLiveMidiCommand(args, fake.service(), out, err) == 2);
        CHECK(fake.calls == 0);
    }
}

TEST_CASE("live MIDI preserves exact boundary selections and explicit overrides") {
    const auto minimum = parseLiveMidiOptions(Args{"midi", "--source-id", "-2147483648", "--output-device-id", "1",
        "--seconds", "1", "--channel", "1", "--gain-db", "-60"});
    CHECK_FALSE(minimum.help);
    CHECK(minimum.options.sourceUniqueId == INT32_MIN);
    CHECK(minimum.options.outputDeviceId == 1);
    CHECK(minimum.options.seconds == 1);
    CHECK(minimum.options.channel == 1);
    CHECK(minimum.options.gainDb == -60);
    const auto maximum = parseLiveMidiOptions(Args{"midi", "--gain-db", "-6", "--channel", "16", "--seconds", "300",
        "--output-device-id", "4294967295", "--source-id", "2147483647"});
    CHECK(maximum.options.sourceUniqueId == INT32_MAX);
    CHECK(maximum.options.outputDeviceId == UINT32_MAX);
    CHECK(maximum.options.seconds == 300);
    CHECK(maximum.options.channel == 16);
    CHECK(maximum.options.gainDb == -6);
}

TEST_CASE("live MIDI dispatch preserves defaults selected controls and service results") {
    for (const int result : {0, 1, 7}) {
        FakePlayback fake; fake.result = result;
        std::ostringstream out, err;
        CHECK(runLiveMidiCommand(validArgs(), fake.service(), out, err) == result);
        CHECK(fake.calls == 1);
        CHECK(fake.received.sourceUniqueId == -42);
        CHECK(fake.received.outputDeviceId == 148);
        CHECK(fake.received.seconds == 30);
        CHECK(fake.received.channel == 1);
        CHECK(fake.received.gainDb == -18);
        CHECK(out.str() == "generated-service-result\n");
        CHECK(err.str().empty());
    }
    auto args = validArgs(); args[6] = "1.25";
    args.insert(args.end(), {"--channel", "8", "--gain-db", "-24.5"});
    FakePlayback fake;
    std::ostringstream out, err;
    CHECK(runLiveMidiCommand(args, fake.service(), out, err) == 0);
    CHECK(fake.received.seconds == 1.25);
    CHECK(fake.received.channel == 8);
    CHECK(fake.received.gainDb == -24.5f);
}

TEST_CASE("live MIDI exceptions and output failures cannot report success") {
    FakePlayback fake;
    auto service = fake.service();
    std::ostringstream out, err;
    SUBCASE("service exception") {
        service = [](const mam::live::LiveMidiOptions&, std::ostream&, std::ostream&) -> int {
            throw std::runtime_error("generated unavailable device");
        };
        CHECK(runLiveMidiCommand(validArgs(), service, out, err) == 1);
        CHECK(err.str().find("generated unavailable device") != std::string::npos);
    }
    SUBCASE("initially failed output prevents activation") {
        out.setstate(std::ios::badbit);
        CHECK(runLiveMidiCommand(validArgs(), service, out, err) == 1);
        CHECK(fake.calls == 0);
        CHECK(runLiveMidiCommand(Args{"--help"}, service, out, err) == 1);
        CHECK(fake.calls == 0);
    }
    SUBCASE("failed service output overrides success") {
        service = [](const mam::live::LiveMidiOptions&, std::ostream& output, std::ostream&) {
            output.setstate(std::ios::badbit);
            return 0;
        };
        CHECK(runLiveMidiCommand(validArgs(), service, out, err) == 1);
    }
}
