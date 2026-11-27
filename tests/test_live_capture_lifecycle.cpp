#include "live/LiveSessionController.hpp"
#include <doctest/doctest.h>

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace {
using namespace mam::live;
using Clock = std::chrono::steady_clock;

struct CaptureBackendState {
    std::mutex mutex;
    std::condition_variable changed;
    bool blockPrepare = false, prepareEntered = false, releasePrepare = false;
    bool omitHistory = false, leaveHistoryEmpty = false, failPrepare = false;
    std::weak_ptr<const AudioHistory> history;
    std::atomic<unsigned> destroyed{0}, closed{0};
    std::atomic<uint32_t> revision{0};
    std::atomic<float> value{0};
};

std::vector<float> generatedOutput(int32_t source) {
    std::vector<float> samples(32);
    for (size_t frame = 0; frame < 16; ++frame) {
        // Binary fractions keep the reference exact across FMA/constant folding.
        const float value = static_cast<float>(source) / 128.0f + static_cast<float>(frame) / 1024.0f;
        samples[frame * 2] = value;
        samples[frame * 2 + 1] = -value;
    }
    return samples;
}

class CaptureBackend final : public LiveSessionBackend {
public:
    explicit CaptureBackend(std::shared_ptr<CaptureBackendState> state) : state_(std::move(state)) {}
    ~CaptureBackend() override { ++state_->destroyed; }
    LiveSessionDeviceInfo prepare(const LiveMidiOptions& options) override {
        std::unique_lock lock(state_->mutex);
        state_->prepareEntered = true;
        state_->changed.notify_all();
        state_->changed.wait(lock, [&] { return !state_->blockPrepare || state_->releasePrepare; });
        if (state_->failPrepare) throw std::runtime_error("generated capture preparation failure");
        samples_ = generatedOutput(options.sourceUniqueId);
        leaveEmpty_ = state_->leaveHistoryEmpty;
        if (!state_->omitHistory && options.captureOutput)
            history_ = std::make_shared<AudioHistory>(48000, 0.01, 0.002);
        state_->history = history_;
        prepared_ = true;
        return {"Generated output", "capture-fixture", "Generated MIDI", 48000, 16, 2, 128};
    }
    void activate() override {
        if (history_ && !leaveEmpty_ && !history_->write(samples_, 16))
            throw std::runtime_error("generated capture write failed");
        active_ = true;
    }
    void verifySelection() override {}
    LiveSessionMetrics metrics() const override {
        LiveSessionMetrics result;
        if (active_ && !closed_) ++callbacks_;
        result.rendererAvailable = prepared_;
        result.completedAudioCallbacks = callbacks_;
        result.renderer.callbacks = callbacks_;
        result.renderer.stopped = closed_;
        result.renderer.parameterValues[0] = state_->value.load();
        result.renderer.parameterRevisions[0] = state_->revision.load();
        return result;
    }
    std::shared_ptr<const AudioHistory> audioHistory() const override { return history_; }
    bool setParameter(LiveParameter parameter, float value) override {
        return validLiveParameter(parameter, value);
    }
    bool setParameterTracked(LiveParameter parameter, float value, uint32_t revision) override {
        if (!setParameter(parameter, value)) return false;
        state_->value.store(value);
        state_->revision.store(revision);
        return true;
    }
    void panic() override {}
    LiveSessionCleanup close() noexcept override {
        if (!closed_) { closed_ = true; ++state_->closed; }
        return {};
    }
private:
    std::shared_ptr<CaptureBackendState> state_;
    std::shared_ptr<AudioHistory> history_;
    std::vector<float> samples_;
    bool prepared_ = false, active_ = false, closed_ = false, leaveEmpty_ = false;
    mutable uint64_t callbacks_ = 0;
};

LiveSessionBackendFactory factory(const std::shared_ptr<CaptureBackendState>& state) {
    return [state] { return std::make_unique<CaptureBackend>(state); };
}

LiveMidiOptions options(int32_t source = 1) {
    LiveMidiOptions value;
    value.sourceUniqueId = source;
    value.outputDeviceId = 2;
    value.outputDeviceUid = "capture-fixture";
    value.seconds = 0;
    value.captureOutput = true;
    return value;
}

template<class Predicate> bool eventually(Predicate predicate) {
    const auto deadline = Clock::now() + std::chrono::seconds(5);
    do {
        if (predicate()) return true;
        std::this_thread::yield();
    } while (Clock::now() < deadline);
    return false;
}

bool entered(const std::shared_ptr<CaptureBackendState>& state) {
    std::unique_lock lock(state->mutex);
    return state->changed.wait_for(lock, std::chrono::seconds(5), [&] { return state->prepareEntered; });
}

void release(const std::shared_ptr<CaptureBackendState>& state) {
    std::lock_guard lock(state->mutex);
    state->releasePrepare = true;
    state->changed.notify_all();
}

struct ReleaseOnExit {
    std::shared_ptr<CaptureBackendState> state;
    ~ReleaseOnExit() { release(state); }
};
}

TEST_CASE("live capture survives stopped backend destruction with exact session metadata") {
    const auto state = std::make_shared<CaptureBackendState>();
    LiveSessionController controller(factory(state));
    CHECK_THROWS_AS(controller.capture(), std::runtime_error);
    CHECK_FALSE(controller.visualization().available);
    REQUIRE(controller.start(options(7)));
    REQUIRE(eventually([&] { return controller.snapshot().state == LiveSessionState::Running; }));
    const auto running = controller.capture();
    CHECK(running.audio.interleaved == generatedOutput(7));
    CHECK(running.audio.startFrame == 0);
    CHECK(running.audio.endFrame == 16);
    CHECK(running.state.state == LiveSessionState::Running);
    CHECK(running.state.captureFrames == 16);
    CHECK(running.state.captureTotalFrames == 16);
    CHECK(running.state.captureSampleRate == 48000);
    CHECK(running.options.sourceUniqueId == 7);
    CHECK(running.options.outputDeviceUid == "capture-fixture");
    CHECK(controller.snapshot().captureFrames == 16);
    const auto visual = controller.visualization();
    CHECK(visual.available);
    CHECK(visual.endFrame == running.audio.endFrame);
    CHECK(visual.windowFrames == 16);
    CHECK(controller.capture().audio.interleaved == running.audio.interleaved);
    controller.requestStop();
    REQUIRE(eventually([&] { return controller.snapshot().state == LiveSessionState::Stopped; }));
    CHECK(state->destroyed.load() == 1);
    CHECK(state->closed.load() == 1);
    CHECK_FALSE(state->history.expired());
    const auto stopped = controller.capture();
    CHECK(stopped.state.state == LiveSessionState::Stopped);
    CHECK(stopped.audio.interleaved == running.audio.interleaved);
    CHECK(stopped.audio.totalFrames == 16);
    CHECK(stopped.state.captureFrames == 16);
    CHECK(controller.visualization().endFrame == visual.endFrame);
    CHECK(controller.visualization().waveformLeft[0].minimum == visual.waveformLeft[0].minimum);
}

TEST_CASE("live capture new start clears old history before the next backend prepares") {
    const auto state = std::make_shared<CaptureBackendState>();
    LiveSessionController controller(factory(state));
    ReleaseOnExit releaseGate{state};
    REQUIRE(controller.start(options(1)));
    REQUIRE(eventually([&] { return controller.snapshot().state == LiveSessionState::Running; }));
    const auto previous = controller.capture();
    controller.requestStop();
    REQUIRE(eventually([&] { return controller.snapshot().state == LiveSessionState::Stopped; }));
    const auto previousHistory = state->history;
    {
        std::lock_guard lock(state->mutex);
        state->blockPrepare = true;
        state->prepareEntered = false;
        state->releasePrepare = false;
    }
    REQUIRE(controller.start(options(9)));
    REQUIRE(entered(state));
    CHECK(previousHistory.expired());
    CHECK(controller.snapshot().captureFrames == 0);
    CHECK_FALSE(controller.visualization().available);
    CHECK_THROWS_AS(controller.capture(), std::runtime_error);
    CHECK(previous.audio.interleaved == generatedOutput(1));
    release(state);
    REQUIRE(eventually([&] { return controller.snapshot().state == LiveSessionState::Running; }));
    const auto current = controller.capture();
    CHECK(current.audio.interleaved == generatedOutput(9));
    CHECK(current.options.sourceUniqueId == 9);
    CHECK(current.audio.startFrame == 0);
    CHECK(current.audio.endFrame == 16);
    CHECK(previous.audio.interleaved != current.audio.interleaved);
}

TEST_CASE("live capture reports unavailable or empty history without failing playback") {
    for (bool omitHistory : {false, true}) {
        const auto state = std::make_shared<CaptureBackendState>();
        state->omitHistory = omitHistory;
        state->leaveHistoryEmpty = !omitHistory;
        LiveSessionController controller(factory(state));
        REQUIRE(controller.start(options()));
        REQUIRE(eventually([&] { return controller.snapshot().state == LiveSessionState::Running; }));
        CHECK_THROWS_AS(controller.capture(), std::runtime_error);
        CHECK_FALSE(controller.visualization().available);
        CHECK(controller.snapshot().state == LiveSessionState::Running);
        CHECK(controller.snapshot().captureFrames == 0);
        CHECK_FALSE(controller.snapshot().captureFaulted);
        controller.requestStop();
        REQUIRE(eventually([&] { return controller.snapshot().state == LiveSessionState::Stopped; }));
        CHECK_THROWS_AS(controller.capture(), std::runtime_error);
        CHECK(controller.snapshot().cleanupComplete);
    }
}

TEST_CASE("live captured samples outlive controller and ring ownership") {
    const auto state = std::make_shared<CaptureBackendState>();
    LiveCapturedAudio detached;
    std::weak_ptr<const AudioHistory> ring;
    {
        LiveSessionController controller(factory(state));
        REQUIRE(controller.start(options(5)));
        REQUIRE(eventually([&] { return controller.snapshot().state == LiveSessionState::Running; }));
        detached = controller.capture();
        ring = state->history;
        CHECK_FALSE(ring.expired());
    }
    CHECK(ring.expired());
    CHECK(state->destroyed.load() == 1);
    CHECK(state->closed.load() == 1);
    CHECK(detached.audio.interleaved == generatedOutput(5));
    CHECK(detached.audio.sampleRate == 48000);
    CHECK(detached.options.sourceUniqueId == 5);
}

TEST_CASE("live controller tracked controls coalesce and reset tokens per new session") {
    const auto state = std::make_shared<CaptureBackendState>();
    state->blockPrepare = true;
    LiveSessionController controller(factory(state));
    ReleaseOnExit releaseGate{state};
    CHECK(controller.setParameterTracked(LiveParameter::CutoffHz, 1000) == 0);
    REQUIRE(controller.start(options()));
    REQUIRE(entered(state));
    CHECK(controller.setParameterTracked(LiveParameter::CutoffHz, 1000) == 1);
    CHECK(controller.setParameterTracked(LiveParameter::CutoffHz, 2000) == 2);
    CHECK(controller.setParameterTracked(LiveParameter::CutoffHz, 2000) == 3);
    CHECK(controller.setParameterTracked(LiveParameter::CutoffHz, -1) == 0);
    CHECK(state->revision.load() == 0);
    release(state);
    REQUIRE(eventually([&] { return controller.snapshot().state == LiveSessionState::Running; }));
    CHECK(state->revision.load() == 3);
    CHECK(state->value.load() == 2000);
    CHECK(controller.setParameterTracked(LiveParameter::CutoffHz, 2000) == 4);
    REQUIRE(eventually([&] { return state->revision.load() == 4; }));
    controller.requestStop();
    REQUIRE(eventually([&] { return controller.snapshot().state == LiveSessionState::Stopped; }));
    CHECK(controller.setParameterTracked(LiveParameter::CutoffHz, 2000) == 0);
    REQUIRE(controller.start(options()));
    CHECK(controller.setParameterTracked(LiveParameter::CutoffHz, 2000) == 1);
    REQUIRE(eventually([&] { return state->revision.load() == 1; }));
}
