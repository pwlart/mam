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
        CHECK(out.str().find("--cutoff-cc") != std::string::npos);
        CHECK(out.str().find("--resonance-cc") != std::string::npos);
        CHECK(out.str().find("--env-mod-cc") != std::string::npos);
        CHECK(out.str().find("cutoff CC74, resonance CC71, filter-envelope amount CC1") != std::string::npos);
        CHECK(out.str().find("excluding sustain CC64") != std::string::npos);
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
    for (const std::string_view option : {"--source-id", "--output-device-id", "--seconds", "--channel", "--gain-db",
                                         "--cutoff-cc", "--resonance-cc", "--env-mod-cc"}) {
        auto args = validArgs();
        args.insert(args.end(), {"--channel", "1", "--gain-db", "-18", "--cutoff-cc", "74",
                                 "--resonance-cc", "71", "--env-mod-cc", "1", option, "1"});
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

TEST_CASE("live MIDI refuses malformed reserved and missing CC routes before activation") {
    for (const std::string_view option : {"--cutoff-cc", "--resonance-cc", "--env-mod-cc"}) {
        CAPTURE(option);
        for (const std::string_view value : {"-1", "64", "120", "121", "123", "127", "128", "256",
                                             "4294967296", "1.0", "1e1", "1x", " 1", "1 ", "+1", ""}) {
            CAPTURE(value);
            auto args = validArgs(); args.insert(args.end(), {option, value});
            FakePlayback fake;
            std::ostringstream out, err;
            CHECK(runLiveMidiCommand(args, fake.service(), out, err) == 2);
            CHECK(fake.calls == 0);
            CHECK(out.str().empty());
            CHECK(err.str().find("integer between 0 and 119") != std::string::npos);
        }
        auto args = validArgs(); args.push_back(option);
        FakePlayback fake;
        std::ostringstream out, err;
        CHECK(runLiveMidiCommand(args, fake.service(), out, err) == 2);
        CHECK(fake.calls == 0);
        CHECK(err.str().find("Missing value") != std::string::npos);
    }
}

TEST_CASE("live MIDI rejects colliding final CC routes including partial overrides") {
    const std::vector<Args> routes{
        {"--cutoff-cc", "71"}, {"--cutoff-cc", "1"},
        {"--resonance-cc", "74"}, {"--resonance-cc", "1"},
        {"--env-mod-cc", "74"}, {"--env-mod-cc", "71"},
        {"--cutoff-cc", "21", "--resonance-cc", "21", "--env-mod-cc", "70"},
        {"--cutoff-cc", "21", "--resonance-cc", "70", "--env-mod-cc", "21"},
        {"--cutoff-cc", "21", "--resonance-cc", "70", "--env-mod-cc", "70"}
    };
    for (const auto& route : routes) {
        auto args = validArgs(); args.insert(args.end(), route.begin(), route.end());
        FakePlayback fake;
        std::ostringstream out, err;
        CHECK(runLiveMidiCommand(args, fake.service(), out, err) == 2);
        CHECK(fake.calls == 0);
        CHECK(out.str().empty());
        CHECK(err.str().find("must be distinct") != std::string::npos);
    }
}

TEST_CASE("live MIDI dispatch accepts CC bounds and swaps after final validation") {
    struct Mapping {
        Args args;
        unsigned cutoff, resonance, envMod;
    };
    const std::vector<Mapping> mappings{
        {{"--cutoff-cc", "0", "--resonance-cc", "119", "--env-mod-cc", "63"}, 0, 119, 63},
        {{"--cutoff-cc", "119", "--resonance-cc", "65", "--env-mod-cc", "0"}, 119, 65, 0},
        {{"--cutoff-cc", "71", "--resonance-cc", "74"}, 71, 74, 1},
        {{"--resonance-cc", "74", "--cutoff-cc", "71"}, 71, 74, 1},
        {{"--env-mod-cc", "74", "--cutoff-cc", "1"}, 1, 71, 74},
        {{"--cutoff-cc", "70", "--env-mod-cc", "21"}, 70, 71, 21}
    };
    for (const auto& mapping : mappings) {
        auto args = validArgs(); args.insert(args.end(), mapping.args.begin(), mapping.args.end());
        FakePlayback fake;
        std::ostringstream out, err;
        CHECK(runLiveMidiCommand(args, fake.service(), out, err) == 0);
        CHECK(fake.calls == 1);
        CHECK(fake.received.controls.cutoff == mapping.cutoff);
        CHECK(fake.received.controls.resonance == mapping.resonance);
        CHECK(fake.received.controls.envMod == mapping.envMod);
        CHECK(fake.received.channel == 1);
        CHECK(fake.received.gainDb == -18);
        CHECK(out.str() == "generated-service-result\n");
        CHECK(err.str().empty());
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
        CHECK(fake.received.controls.cutoff == 74);
        CHECK(fake.received.controls.resonance == 71);
        CHECK(fake.received.controls.envMod == 1);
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
