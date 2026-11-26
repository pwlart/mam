#include "app/HardwareCli.hpp"
#include <doctest/doctest.h>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace mam::hardware;
using Args = std::vector<std::string_view>;
struct FakeHardware {
    int audioCalls = 0, midiCalls = 0, monitorCalls = 0;
    int32_t selected = 0;
    double duration = 0;
    int monitorResult = 0;
    nlohmann::json audio{{"status", "ok"}, {"devices", nlohmann::json::array()}};
    nlohmann::json midi{{"status", "ok"}, {"sources", nlohmann::json::array()}};
    HardwareServices services() {
        return {
            [this] { ++audioCalls; return audio; },
            [this] { ++midiCalls; return midi; },
            [this](int32_t id, double seconds, std::ostream& out, std::ostream&) {
                ++monitorCalls; selected = id; duration = seconds;
                out << "{\"fixture\":true}\n";
                return monitorResult;
            }};
    }
};
}

TEST_CASE("hardware help never calls discovery or starts a monitor") {
    for (const Args& args : {Args{}, Args{"--help"}, Args{"-h"}, Args{"list", "--help"}, Args{"midi-monitor", "--help"}}) {
        FakeHardware fake;
        std::ostringstream out, err;
        CHECK(runHardwareCommand(args, fake.services(), out, err) == 0);
        CHECK(out.str().find("--source-id") != std::string::npos);
        CHECK(err.str().empty());
        CHECK(fake.audioCalls + fake.midiCalls + fake.monitorCalls == 0);
    }
}

TEST_CASE("hardware monitor requires explicit finite bounded selection before device calls") {
    const std::vector<Args> invalid{
        {"play"}, {"list", "--source-id", "1"}, {"midi-monitor"},
        {"midi-monitor", "--source-id", "1"}, {"midi-monitor", "--seconds", "2"},
        {"midi-monitor", "--source-id", "1", "--seconds"},
        {"midi-monitor", "--source-id", "1", "--seconds", "2", "--source-id", "2"},
        {"midi-monitor", "--source-id", "1", "--seconds", "2", "--seconds", "3"},
        {"midi-monitor", "--source-id", "1", "--seconds", "2", "--send", "note"},
        {"midi-monitor", "--help", "--source-id", "1"}};
    for (const auto& args : invalid) {
        FakeHardware fake;
        std::ostringstream out, err;
        CHECK(runHardwareCommand(args, fake.services(), out, err) == 2);
        CHECK(out.str().empty());
        CHECK_FALSE(err.str().empty());
        CHECK(fake.audioCalls + fake.midiCalls + fake.monitorCalls == 0);
    }
}

TEST_CASE("hardware monitor rejects coerced or overflowing identifiers and durations") {
    for (const auto id : {"0", "2147483648", "-2147483649", "1.5", "1x", " 1", "+1", ""}) {
        CAPTURE(id);
        CHECK_THROWS_AS(parseHardwareOptions(Args{"midi-monitor", "--source-id", id, "--seconds", "1"}), std::invalid_argument);
    }
    for (const auto seconds : {"0", "-1", "0.99", "300.01", "nan", "inf", "1e999", "2x", " 2", ""}) {
        CAPTURE(seconds);
        CHECK_THROWS_AS(parseHardwareOptions(Args{"midi-monitor", "--source-id", "1", "--seconds", seconds}), std::invalid_argument);
    }
    const auto minimum = parseHardwareOptions(Args{"midi-monitor", "--source-id", "-2147483648", "--seconds", "1"});
    CHECK(minimum.sourceUniqueId == INT32_MIN);
    CHECK(minimum.seconds == 1);
    const auto maximum = parseHardwareOptions(Args{"midi-monitor", "--seconds", "300", "--source-id", "2147483647"});
    CHECK(maximum.sourceUniqueId == INT32_MAX);
    CHECK(maximum.seconds == 300);
}

TEST_CASE("hardware inventory preserves explicit empty discovery without claiming a device") {
    FakeHardware fake;
    std::ostringstream out, err;
    CHECK(runHardwareCommand(Args{"list"}, fake.services(), out, err) == 0);
    const auto report = nlohmann::json::parse(out.str());
    CHECK(report.at("schema_version") == 1);
    CHECK(report.at("command") == "hardware.list");
    CHECK(report.at("status") == "ok");
    CHECK(report.at("audio").at("devices").empty());
    CHECK(report.at("midi").at("sources").empty());
    CHECK(fake.audioCalls == 1);
    CHECK(fake.midiCalls == 1);
    CHECK(fake.monitorCalls == 0);
    CHECK(err.str().empty());
}

TEST_CASE("hardware partial discovery preserves errors and successful peer results") {
    FakeHardware fake;
    fake.audio = {{"status", "partial"}, {"errors", {{{"os_status", -50}, {"property", "nominal_sample_rate_hz"}}}}};
    fake.midi["sources"] = {{{"unique_id", -42}, {"name", "Generated fixture"}}};
    std::ostringstream out, err;
    CHECK(runHardwareCommand(Args{"list"}, fake.services(), out, err) == 1);
    const auto report = nlohmann::json::parse(out.str());
    CHECK(report.at("status") == "partial");
    CHECK(report.at("audio") == fake.audio);
    CHECK(report.at("midi") == fake.midi);
}

TEST_CASE("hardware monitor passes exact selected source duration and backend failure") {
    for (const int result : {0, 1}) {
        FakeHardware fake;
        fake.monitorResult = result;
        std::ostringstream out, err;
        CHECK(runHardwareCommand(Args{"midi-monitor", "--source-id", "-42", "--seconds", "1.25"}, fake.services(), out, err) == result);
        CHECK(fake.selected == -42);
        CHECK(fake.duration == 1.25);
        CHECK(fake.monitorCalls == 1);
        CHECK(fake.audioCalls + fake.midiCalls == 0);
        CHECK(out.str() == "{\"fixture\":true}\n");
    }
}

TEST_CASE("hardware backend exceptions and failed output cannot report success") {
    FakeHardware fake;
    auto services = fake.services();
    std::ostringstream out, err;
    SUBCASE("backend exception") {
        services.audioDevices = []() -> nlohmann::json { throw std::runtime_error("fixture unavailable"); };
        CHECK(runHardwareCommand(Args{"list"}, services, out, err) == 1);
        CHECK(err.str().find("fixture unavailable") != std::string::npos);
        CHECK(out.str().empty());
    }
    SUBCASE("failed output stream") {
        out.setstate(std::ios::badbit);
        CHECK(runHardwareCommand(Args{"list"}, services, out, err) == 1);
    }
}
