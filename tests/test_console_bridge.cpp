#include "../apps/macos/bridge/MAMBridge.h"
#include <doctest/doctest.h>
#include <nlohmann/json.hpp>
#include <array>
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
    CHECK(metadata.at("schema_version") == 2);
    REQUIRE(metadata.at("parameters").size() == 12);
    CHECK(metadata.at("core_build").at("component") == "core");
    CHECK(metadata.at("core_build").at("version").is_string());
    CHECK(metadata.at("core_build").at("git_revision").is_string());
    const auto& cutoff = metadata.at("parameters").at(0);
    CHECK(cutoff.at("id") == 0);
    CHECK(cutoff.at("minimum") == 80);
    CHECK(cutoff.at("maximum") == 8000);
    CHECK(cutoff.at("default_value") == 800);
    const auto initial = takeJson(mam_console_snapshot_json(console.get()));
    CHECK(initial.at("state") == "idle");
    CHECK(initial.at("audio_started") == false);
    const auto& observation = initial.at("renderer").at("controller");
    CHECK(observation.at("keys").empty());
    CHECK(observation.at("voices").empty());
    CHECK(observation.at("events").empty());
    CHECK(observation.at("evicted") == 0);
    CHECK(observation.at("bend").is_null());
    REQUIRE(observation.at("cc").size() == 128);
    CHECK(observation.at("cc").at(1).is_null());
    CHECK(initial.at("renderer").at("active_note") == -1);
    CHECK(initial.at("renderer").at("active_voices") == 0);
    CHECK(initial.at("renderer").at("stolen_voices") == 0);
    CHECK(initial.at("renderer").at("parameter_values").size() == 12);
    CHECK(initial.at("renderer").at("parameter_revisions").size() == 12);
    CHECK(initial.at("capture").at("frames") == 0);
    CHECK(mam_console_set_parameter_tracked(console.get(), 0, 2400) == 0);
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

TEST_CASE("console capture without audio reports an error without device activation") {
    std::unique_ptr<MamConsole, decltype(&mam_console_destroy)> console(mam_console_create(), mam_console_destroy);
    REQUIRE(console != nullptr);
    for (const auto* context : {"{}", "[]", "bad json"}) {
        std::unique_ptr<MamCapture, decltype(&mam_capture_destroy)> capture(mam_console_capture(console.get(), context), mam_capture_destroy);
        REQUIRE(capture != nullptr);
        REQUIRE(mam_capture_error(capture.get()) != nullptr);
        const auto result = takeJson(mam_capture_export(capture.get(), "unused-debug-output.wav"));
        CHECK(result.at("status") == "error");
        CHECK_FALSE(result.at("error").get<std::string>().empty());
    }
    const std::string tooLarge(65537, 'x');
    std::unique_ptr<MamCapture, decltype(&mam_capture_destroy)> oversized(mam_console_capture(console.get(), tooLarge.c_str()), mam_capture_destroy);
    REQUIRE(oversized != nullptr);
    CHECK(takeJson(mam_capture_export(oversized.get(), nullptr)).at("status") == "error");
    CHECK(takeJson(mam_capture_export(nullptr, nullptr)).at("status") == "error");
    CHECK(mam_capture_error(nullptr) != nullptr);
    CHECK(takeJson(mam_console_snapshot_json(console.get())).at("state") == "idle");
    CHECK(takeJson(mam_console_snapshot_json(console.get())).at("audio_started") == false);
}

TEST_CASE("console visualization without audio is an empty observation without activation") {
    std::unique_ptr<MamConsole, decltype(&mam_console_destroy)> console(mam_console_create(), mam_console_destroy);
    REQUIRE(console != nullptr);
    const auto view = takeJson(mam_console_visualization_json(console.get()));
    CHECK(view.at("schema_version") == 1);
    CHECK(view.at("available") == false);
    CHECK(view.at("sample_rate") == 0);
    CHECK(view.at("end_frame") == 0);
    CHECK(view.at("window_frames") == 0);
    CHECK(view.at("fft_size") == 0);
    CHECK(view.at("resolution_hz") == 0);
    CHECK(view.at("waveform_seconds") == 0);
    CHECK(view.at("waveform_left").empty());
    CHECK(view.at("waveform_right").empty());
    CHECK(view.at("bands").empty());
    CHECK(takeJson(mam_console_visualization_json(nullptr)).at("status") == "error");
    CHECK(takeJson(mam_console_snapshot_json(console.get())).at("state") == "idle");
    CHECK(takeJson(mam_console_snapshot_json(console.get())).at("audio_started") == false);
}

TEST_CASE("console metadata declares selectable instruments and discrete waveform choices") {
    const auto metadata = takeJson(mam_console_parameters_json());
    const auto& instruments = metadata.at("instruments");
    REQUIRE(instruments.size() == 2);
    CHECK(instruments.at(0).at("id") == 0);
    CHECK(instruments.at(0).at("name") == "Acid");
    CHECK(instruments.at(0).at("voices") == 1);
    CHECK(instruments.at(1).at("id") == 1);
    CHECK(instruments.at(1).at("name") == "Poly");
    CHECK(instruments.at(1).at("voices") == 8);
    const auto& parameters = metadata.at("parameters");
    REQUIRE(parameters.size() == 12);
    for (size_t index = 0; index < parameters.size(); ++index) {
        const auto& parameter = parameters.at(index);
        CHECK(parameter.at("id") == index);
        CHECK(parameter.at("minimum").get<float>() <= parameter.at("default_value").get<float>());
        CHECK(parameter.at("maximum").get<float>() >= parameter.at("default_value").get<float>());
        CHECK(parameter.at("instruments") == ((index >= 5 && index <= 8)
            ? nlohmann::json::array({1}) : nlohmann::json::array({0, 1})));
        if (index != 4) CHECK(parameter.at("choices").empty());
    }
    const auto& waveform = parameters.at(4);
    REQUIRE(waveform.at("choices").size() == 4);
    constexpr std::array names{"Saw", "Square", "Triangle", "Sine"};
    for (size_t index = 0; index < names.size(); ++index) {
        const auto& choice = waveform.at("choices").at(index);
        CHECK(choice.at("value") == index);
        CHECK(choice.at("name") == names[index]);
        CHECK(choice.at("instruments") == (index < 2
            ? nlohmann::json::array({0, 1}) : nlohmann::json::array({1})));
    }
}

TEST_CASE("console rejects invalid instrument sound payloads before activation") {
    std::unique_ptr<MamConsole, decltype(&mam_console_destroy)> console(mam_console_create(), mam_console_destroy);
    REQUIRE(console != nullptr);
    constexpr std::array<float, 12> defaults{800, 0.3f, 0.5f, -18, 0, 10, 250, 0.7f, 500, 5, 0.08f, 0};
    auto start = [&](int instrument, const float* parameters, uint32_t count) {
        const auto accepted = mam_console_start_instrument(console.get(), 1, 1, 1, 74, 71, 1,
                                                          "generated-fixture", instrument, parameters, count);
        CHECK(accepted == 0);
        const auto state = takeJson(mam_console_snapshot_json(console.get()));
        CHECK(state.at("state") == "idle");
        CHECK(state.at("audio_started") == false);
        CHECK_FALSE(state.at("error").get<std::string>().empty());
    };
    start(-1, defaults.data(), 12);
    start(2, defaults.data(), 12);
    start(256, defaults.data(), 12);
    start(1, nullptr, 12);
    start(1, defaults.data(), 0);
    start(1, defaults.data(), 11);
    start(1, defaults.data(), 13);
    auto values = defaults;
    values[4] = 0.5f;
    start(1, values.data(), 12);
    values[4] = 2;
    start(0, values.data(), 12); // Triangle is a Poly-only choice.
    values = defaults;
    values[5] = 11;
    start(0, values.data(), 12); // Inactive Acid envelope must stay at its default.
    for (size_t index = 0; index < values.size(); ++index) {
        values = defaults;
        values[index] = std::numeric_limits<float>::quiet_NaN();
        start(1, values.data(), 12);
        start(0, values.data(), 12);
    }
    values = defaults;
    values[3] = -5;
    start(1, values.data(), 12);
    values = defaults;
    values[8] = 9000;
    start(1, values.data(), 12);
}

TEST_CASE("console bridge rejects missing handles") {
    CHECK(mam_console_snapshot_json(nullptr) == nullptr);
    CHECK(mam_console_set_parameter(nullptr, 0, 1000) == 0);
    CHECK(mam_console_start(nullptr, 1, 1, 1, -18, 74, 71, 1, "fixture", 800, 0.3f, 0.5f) == 0);
    CHECK(mam_console_start_instrument(nullptr, 1, 1, 1, 74, 71, 1, "fixture", 1, nullptr, 0) == 0);
    mam_console_stop(nullptr);
    mam_console_panic(nullptr);
    mam_console_destroy(nullptr);
    mam_console_free_string(nullptr);
}
