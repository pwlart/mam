#include "../apps/macos/bridge/MAMBridge.h"
#include <doctest/doctest.h>
#include <nlohmann/json.hpp>
#include <limits>
#include <memory>

namespace {
nlohmann::json takeJson(char* text) {
    std::unique_ptr<char, decltype(&mam_console_free_string)> owned(text, mam_console_free_string);
    REQUIRE(owned != nullptr);
    return nlohmann::json::parse(owned.get());
}
}

TEST_CASE("console bridge creation and metadata never activate hardware") {
    std::unique_ptr<MamConsole, decltype(&mam_console_destroy)> console(mam_console_create(), mam_console_destroy);
    REQUIRE(console != nullptr);
    const auto metadata = takeJson(mam_console_parameters_json());
    CHECK(metadata.at("schema_version") == 1);
    REQUIRE(metadata.at("parameters").size() == 4);
    const auto& cutoff = metadata.at("parameters").at(0);
    CHECK(cutoff.at("id") == 0);
    CHECK(cutoff.at("minimum") == 80);
    CHECK(cutoff.at("maximum") == 8000);
    CHECK(cutoff.at("default_value") == 800);
    const auto initial = takeJson(mam_console_snapshot_json(console.get()));
    CHECK(initial.at("state") == "idle");
    CHECK(initial.at("audio_started") == false);
    CHECK(initial.at("renderer").at("active_note") == -1);
    // Invalid requests are rejected without ever invoking native discovery.
    CHECK(mam_console_start(console.get(), 0, 0, 1, -18, 74, 71, 1, "fixture", 800, 0.3f, 0.5f) == 0);
    CHECK(mam_console_start(console.get(), 1, 1, 1, -18, 74, 71, 1, "", 800, 0.3f, 0.5f) == 0);
    CHECK(mam_console_set_parameter(console.get(), 256, 0) == 0);
    CHECK(mam_console_set_parameter(console.get(), -1, 0) == 0);
    CHECK(mam_console_set_parameter(console.get(), 0, std::numeric_limits<float>::quiet_NaN()) == 0);
    mam_console_panic(console.get());
    mam_console_stop(console.get());
    CHECK(takeJson(mam_console_snapshot_json(console.get())).at("audio_started") == false);
}

TEST_CASE("console bridge rejects missing handles") {
    CHECK(mam_console_snapshot_json(nullptr) == nullptr);
    CHECK(mam_console_set_parameter(nullptr, 0, 1000) == 0);
    CHECK(mam_console_start(nullptr, 1, 1, 1, -18, 74, 71, 1, "fixture", 800, 0.3f, 0.5f) == 0);
    mam_console_stop(nullptr);
    mam_console_panic(nullptr);
    mam_console_destroy(nullptr);
    mam_console_free_string(nullptr);
}
