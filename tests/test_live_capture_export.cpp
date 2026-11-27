#include "live/LiveCaptureExport.hpp"
#include "io/NativeAudio.hpp"
#include <doctest/doctest.h>
#include <atomic>
#include <barrier>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <thread>
#include <vector>
#include <unistd.h>

namespace {
namespace fs = std::filesystem;
using namespace mam::live;
using Json = nlohmann::json;

struct CaptureScratch {
    fs::path path;
    CaptureScratch() {
        auto pattern = (fs::temp_directory_path() / "mam-capture-export-XXXXXX").string();
        const char* created = ::mkdtemp(pattern.data());
        if (!created) throw std::runtime_error("Cannot create capture test directory");
        path = created;
    }
    ~CaptureScratch() { std::error_code ignored; fs::remove_all(path, ignored); }
};

AudioHistorySnapshot fixture() {
    AudioHistorySnapshot snapshot;
    snapshot.sampleRate = 48000;
    snapshot.startFrame = 120;
    snapshot.endFrame = 124;
    snapshot.totalFrames = 124;
    snapshot.overwrittenFrames = 16;
    snapshot.snapshotAttempts = 1;
    snapshot.interleaved = {0.25f, -0.5f, 0.75f, 0.5f, -0.5f, 0.25f, 0, -0.25f};
    return snapshot;
}

std::string contents(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

void requireOnlyPair(const fs::path& path) {
    size_t count = 0;
    for (const auto& entry : fs::directory_iterator(path)) {
        CHECK(entry.is_regular_file());
        ++count;
    }
    CHECK(count == 2);
}
}

TEST_CASE("live capture export preserves exact stereo PCM and reproducible metadata") {
    CaptureScratch scratch;
    const auto source = fixture();
    const Json context = {{"core", {{"version", "0.1.0"}, {"git_revision", "fixture-core"}}},
                          {"console", {{"git_revision", "fixture-console"}}},
                          {"parameters", {800, 0.3, 0.5, -18}}};
    const auto result = exportLiveCapture(source, scratch.path / "capture.wav", context);
    CHECK(result.at("status") == "exported");
    CHECK(result.at("context") == context);
    CHECK(result.at("frames") == 4);
    CHECK(result.at("sample_rate").get<double>() == 48000);
    CHECK(result.at("start_frame") == 120);
    CHECK(result.at("end_frame") == 124);
    CHECK(result.at("duration_seconds").get<double>() == doctest::Approx(4.0 / 48000));
    CHECK(result.at("levels")[0].at("peak") == 0.75);
    CHECK(result.at("levels")[1].at("peak") == 0.5);
    CHECK(result.at("levels")[0].at("rms").get<double>() == doctest::Approx(std::sqrt(0.21875)));
    CHECK(result.at("levels")[1].at("rms").get<double>() == doctest::Approx(std::sqrt(0.15625)));
    CHECK(result.at("pcm_sha1") == "ad8656c8dc28904b987f39926426552940031436");
    CHECK(Json::parse(contents(scratch.path / "capture.json")) == result);
    mam::AudioReader reader(scratch.path / "capture.wav");
    CHECK(reader.info().sampleRate == 48000);
    CHECK(reader.info().channels == 2);
    CHECK(reader.info().frames == 4);
    std::vector<float> actual(8);
    reader.readAt(0, actual);
    CHECK(actual == source.interleaved);
    requireOnlyPair(scratch.path);
}

TEST_CASE("live capture export rejects invalid snapshots without creating files") {
    CaptureScratch scratch;
    const auto target = scratch.path / "capture.wav";
    auto source = fixture();
    SUBCASE("empty capture") { source.interleaved.clear(); source.endFrame = source.startFrame; }
    SUBCASE("reversed range") { source.endFrame = source.startFrame - 1; }
    SUBCASE("incomplete stereo frame") { source.interleaved.pop_back(); }
    SUBCASE("mismatched frame count") { ++source.endFrame; }
    SUBCASE("unpublished frame") { source.totalFrames = source.endFrame - 1; }
    SUBCASE("unrepresentable range") { source.startFrame = 0; source.endFrame = UINT64_MAX; source.totalFrames = UINT64_MAX; }
    SUBCASE("nonfinite sample") { source.interleaved[4] = std::numeric_limits<float>::quiet_NaN(); }
    SUBCASE("infinite sample") { source.interleaved[4] = std::numeric_limits<float>::infinity(); }
    SUBCASE("fractional sample rate") { source.sampleRate = 44100.5; }
    SUBCASE("rate too high") { source.sampleRate = 192001; }
    SUBCASE("rate too low") { source.sampleRate = 7999; }
    SUBCASE("rate not finite") { source.sampleRate = std::numeric_limits<double>::quiet_NaN(); }
    SUBCASE("impossible overwritten count") { source.overwrittenFrames = source.totalFrames + 1; }
    CHECK_THROWS_AS(exportLiveCapture(source, target, Json::object()), std::invalid_argument);
    CHECK(fs::is_empty(scratch.path));
}

TEST_CASE("live capture export refuses existing WAV or sidecar without modifying either") {
    CaptureScratch scratch;
    const auto wav = scratch.path / "capture.wav";
    const auto metadata = scratch.path / "capture.json";
    fs::path protectedPath;
    SUBCASE("WAV exists") { protectedPath = wav; }
    SUBCASE("sidecar exists") { protectedPath = metadata; }
    { std::ofstream file(protectedPath); file << "keep this exact content"; }
    CHECK_THROWS(exportLiveCapture(fixture(), wav, Json::object()));
    CHECK(contents(protectedPath) == "keep this exact content");
    CHECK_FALSE(fs::exists(protectedPath == wav ? metadata : wav));
    CHECK(std::distance(fs::directory_iterator(scratch.path), fs::directory_iterator{}) == 1);
}

TEST_CASE("live capture export refuses a dangling destination symlink") {
    CaptureScratch scratch;
    const auto wav = scratch.path / "capture.wav";
    const auto missing = scratch.path / "do-not-create.wav";
    fs::create_symlink(missing, wav);
    CHECK_THROWS(exportLiveCapture(fixture(), wav, Json::object()));
    CHECK(fs::is_symlink(fs::symlink_status(wav)));
    CHECK(fs::read_symlink(wav) == missing);
    CHECK_FALSE(fs::exists(missing));
    CHECK_FALSE(fs::exists(scratch.path / "capture.json"));
}

TEST_CASE("live capture export reports retained faulted history without altering the samples") {
    CaptureScratch scratch;
    auto source = fixture();
    source.captureFaulted = true;
    source.droppedFrames = 512;
    source.snapshotAttempts = 3;
    const auto result = exportLiveCapture(source, scratch.path / "retained.wav", Json::object());
    CHECK(result.at("capture_faulted") == true);
    CHECK(result.at("dropped_capture_frames") == 512);
    CHECK(result.at("overwritten_frames") == 16);
    CHECK(result.at("snapshot_attempts") == 3);
    CHECK(result.at("frames") == 4);
    std::vector<float> actual(8);
    mam::AudioReader reader(scratch.path / "retained.wav");
    reader.readAt(0, actual);
    CHECK(actual == source.interleaved);
}

TEST_CASE("live capture export validates path and context before touching destinations") {
    CaptureScratch scratch;
    const auto source = fixture();
    CHECK_THROWS_AS(exportLiveCapture(source, {}, Json::object()), std::invalid_argument);
    CHECK_THROWS_AS(exportLiveCapture(source, scratch.path / "capture.mp3", Json::object()), std::invalid_argument);
    CHECK_THROWS_AS(exportLiveCapture(source, scratch.path / "missing/capture.wav", Json::object()), std::invalid_argument);
    CHECK_THROWS_AS(exportLiveCapture(source, scratch.path / "capture.wav", Json::array()), std::invalid_argument);
    const Json invalidText = {{"bad", std::string(1, static_cast<char>(0xff))}};
    CHECK_THROWS(exportLiveCapture(source, scratch.path / "capture.wav", invalidText));
    CHECK(fs::is_empty(scratch.path));
}

TEST_CASE("live capture export concurrent publication has one owner and no partial pair") {
    CaptureScratch scratch;
    const auto source = fixture();
    const auto target = scratch.path / "race.wav";
    std::barrier ready(2);
    std::atomic<unsigned> successes{0}, failures{0};
    const auto attempt = [&](int owner) {
        ready.arrive_and_wait();
        try { static_cast<void>(exportLiveCapture(source, target, {{"owner", owner}})); ++successes; }
        catch (const std::exception&) { ++failures; }
    };
    std::thread first(attempt, 1), second(attempt, 2);
    first.join(); second.join();
    CHECK(successes == 1);
    CHECK(failures == 1);
    const auto manifest = Json::parse(contents(scratch.path / "race.json"));
    const int owner = manifest.at("context").at("owner");
    CHECK((owner == 1 || owner == 2));
    mam::AudioReader reader(target);
    CHECK(reader.info().frames == 4);
    requireOnlyPair(scratch.path);
}
