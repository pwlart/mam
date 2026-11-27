#include "live/LiveSessionController.hpp"
#include "live/LiveSessionWatchdog.hpp"
#include <doctest/doctest.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace {
using namespace mam::live;
using Clock = std::chrono::steady_clock;

struct FakeState {
    std::mutex mutex;
    std::condition_variable changed;
    bool blockPrepare = false, prepareEntered = false, releasePrepare = false;
    bool blockClose = false, closeEntered = false, releaseClose = false;
    bool failPrepare = false, failUnknown = false, incompleteClose = false;
    std::atomic<bool> fault{false}, failVerify{false};
    std::atomic<unsigned> factories{0}, activations{0}, closes{0}, destroyed{0}, controls{0}, panics{0};
    std::atomic<float> cutoff{0}, cutoffAtActivation{0};
    std::atomic<unsigned> controlsAtActivation{0};
    std::atomic<LiveInstrument> instrument{LiveInstrument::Acid};
    std::array<std::atomic<float>, liveParameterCount> parameterValues{};
    std::array<std::atomic<float>, liveParameterCount> valuesAtActivation{};
};

class FakeBackend final : public LiveSessionBackend {
public:
    explicit FakeBackend(std::shared_ptr<FakeState> state) : state_(std::move(state)) {}
    ~FakeBackend() override { state_->destroyed.fetch_add(1); }
    LiveSessionDeviceInfo prepare(const LiveMidiOptions& options) override {
        state_->instrument.store(options.instrument);
        std::unique_lock lock(state_->mutex);
        state_->prepareEntered = true;
        state_->changed.notify_all();
        state_->changed.wait(lock, [&] { return !state_->blockPrepare || state_->releasePrepare; });
        if (state_->failPrepare) throw std::runtime_error("generated startup failure");
        if (state_->failUnknown) throw 7;
        prepared_ = true;
        return {"Generated output", "fixture-output", "Generated MIDI", 48000, 128, 2, 512};
    }
    void activate() override {
        for (size_t i = 0; i < liveParameterCount; ++i)
            state_->valuesAtActivation[i].store(state_->parameterValues[i].load());
        state_->cutoffAtActivation.store(state_->cutoff.load());
        state_->controlsAtActivation.store(state_->controls.load());
        active_ = true; state_->activations.fetch_add(1);
    }
    void verifySelection() override {
        if (state_->failVerify.load()) throw std::runtime_error("generated device disappearance");
    }
    LiveSessionMetrics metrics() const override {
        LiveSessionMetrics result;
        result.rendererAvailable = prepared_;
        if (active_ && !closed_) ++callbacks_;
        result.completedAudioCallbacks = callbacks_;
        result.renderer.callbacks = callbacks_;
        result.renderer.stopped = closed_;
        result.renderer.faults = state_->fault.load() ? 1 : 0;
        return result;
    }
    bool setParameter(LiveParameter parameter, float value) override {
        if (!validLiveParameter(state_->instrument.load(), parameter, value)) return false;
        state_->parameterValues[static_cast<size_t>(parameter)].store(value);
        if (parameter == LiveParameter::CutoffHz) state_->cutoff.store(value);
        state_->controls.fetch_add(1);
        return true;
    }
    void panic() override { state_->panics.fetch_add(1); }
    LiveSessionCleanup close() noexcept override {
        if (closed_) return cleanup_;
        std::unique_lock lock(state_->mutex);
        state_->closeEntered = true;
        state_->changed.notify_all();
        state_->changed.wait(lock, [&] { return !state_->blockClose || state_->releaseClose; });
        closed_ = true;
        state_->closes.fetch_add(1);
        cleanup_.contextRetained = state_->incompleteClose;
        return cleanup_;
    }
private:
    std::shared_ptr<FakeState> state_;
    bool prepared_ = false, active_ = false, closed_ = false;
    mutable uint64_t callbacks_ = 0;
    LiveSessionCleanup cleanup_;
};

LiveSessionBackendFactory factory(const std::shared_ptr<FakeState>& state) {
    return [state] {
        state->factories.fetch_add(1);
        return std::make_unique<FakeBackend>(state);
    };
}

LiveMidiOptions options() {
    LiveMidiOptions result;
    result.sourceUniqueId = 1;
    result.outputDeviceId = 2;
    result.outputDeviceUid = "fixture-output";
    result.seconds = 0;
    return result;
}

template<class Predicate> bool eventually(Predicate predicate) {
    const auto deadline = Clock::now() + std::chrono::seconds(5);
    do {
        if (predicate()) return true;
        std::this_thread::yield();
    } while (Clock::now() < deadline);
    return false;
}

bool terminal(const LiveSessionSnapshot& snapshot) {
    return snapshot.state == LiveSessionState::Stopped || snapshot.state == LiveSessionState::Failed;
}

void release(const std::shared_ptr<FakeState>& state) {
    std::lock_guard lock(state->mutex);
    state->releasePrepare = state->releaseClose = true;
    state->changed.notify_all();
}

struct ReleaseOnExit {
    std::shared_ptr<FakeState> state;
    ~ReleaseOnExit() { release(state); }
};

bool entered(const std::shared_ptr<FakeState>& state, bool prepare) {
    std::unique_lock lock(state->mutex);
    return state->changed.wait_for(lock, std::chrono::seconds(5), [&] {
        return prepare ? state->prepareEntered : state->closeEntered;
    });
}
}

TEST_CASE("live session construction and invalid options never call devices") {
    const auto state = std::make_shared<FakeState>();
    LiveSessionController controller(factory(state));
    CHECK(controller.snapshot().state == LiveSessionState::Idle);
    CHECK(state->factories == 0);
    auto invalid = options();
    invalid.sourceUniqueId = 0;
    CHECK_FALSE(controller.start(invalid));
    invalid = options(); invalid.seconds = -1;
    CHECK_FALSE(controller.start(invalid));
    invalid = options(); invalid.seconds = std::numeric_limits<double>::infinity();
    CHECK_FALSE(controller.start(invalid));
    invalid = options(); invalid.gainDb = 0;
    CHECK_FALSE(controller.start(invalid));
    invalid = options(); invalid.controls.cutoff = 64;
    CHECK_FALSE(controller.start(invalid));
    invalid = options(); invalid.initialParameters = {9000, 0.3f, 0.5f};
    CHECK_FALSE(controller.start(invalid));
    CHECK(state->factories == 0);
    CHECK(controller.snapshot().restartAllowed);
    CHECK_FALSE(controller.setParameter(LiveParameter::CutoffHz, 1000));
}

TEST_CASE("live session repeats start stop with cleanup before terminal publication") {
    const auto state = std::make_shared<FakeState>();
    LiveSessionController controller(factory(state));
    for (unsigned attempt = 1; attempt <= 12; ++attempt) {
        REQUIRE(controller.start(options()));
        REQUIRE(eventually([&] { return controller.snapshot().state == LiveSessionState::Running; }));
        const auto running = controller.snapshot();
        CHECK(running.audioStarted);
        CHECK(running.sampleRate == 48000);
        CHECK(running.bufferFrames == 128);
        CHECK(running.device.outputUid == "fixture-output");
        CHECK_FALSE(controller.start(options()));
        controller.requestStop();
        REQUIRE(eventually([&] { return terminal(controller.snapshot()); }));
        CHECK(controller.snapshot().state == LiveSessionState::Stopped);
        CHECK(controller.snapshot().cleanupComplete);
        CHECK(controller.snapshot().restartAllowed);
        CHECK(state->closes == attempt);
        CHECK(state->destroyed == attempt);
    }
}

TEST_CASE("live session cancellation during prepare prevents activation") {
    const auto state = std::make_shared<FakeState>();
    state->blockPrepare = true;
    LiveSessionController controller(factory(state));
    ReleaseOnExit releaseGate{state};
    REQUIRE(controller.start(options()));
    REQUIRE(entered(state, true));
    CHECK(controller.snapshot().state == LiveSessionState::Preparing);
    CHECK_FALSE(controller.snapshot().audioStarted);
    controller.requestStop();
    CHECK(controller.snapshot().state == LiveSessionState::Stopping);
    release(state);
    REQUIRE(eventually([&] { return terminal(controller.snapshot()); }));
    CHECK(controller.snapshot().state == LiveSessionState::Stopped);
    CHECK(state->activations == 0);
    CHECK(state->closes == 1);
}

TEST_CASE("live session snapshots remain available during blocked device cleanup") {
    const auto state = std::make_shared<FakeState>();
    state->blockClose = true;
    LiveSessionController controller(factory(state));
    ReleaseOnExit releaseGate{state};
    REQUIRE(controller.start(options()));
    REQUIRE(eventually([&] { return controller.snapshot().state == LiveSessionState::Running; }));
    controller.requestStop();
    REQUIRE(entered(state, false));
    CHECK(controller.snapshot().state == LiveSessionState::Stopping);
    CHECK_FALSE(controller.snapshot().cleanupComplete);
    CHECK_FALSE(controller.start(options()));
    release(state);
    REQUIRE(eventually([&] { return terminal(controller.snapshot()); }));
    CHECK(controller.snapshot().cleanupComplete);
}

TEST_CASE("live session coalesces UI controls separately from MIDI and validates them") {
    const auto state = std::make_shared<FakeState>();
    state->blockPrepare = true;
    LiveSessionController controller(factory(state));
    ReleaseOnExit releaseGate{state};
    REQUIRE(controller.start(options()));
    REQUIRE(entered(state, true));
    for (unsigned i = 0; i < 1000; ++i)
        REQUIRE(controller.setParameter(LiveParameter::CutoffHz, 1000.0f + static_cast<float>(i)));
    REQUIRE(controller.setParameter(LiveParameter::CutoffHz, 7500));
    CHECK_FALSE(controller.setParameter(LiveParameter::CutoffHz, 9000));
    CHECK_FALSE(controller.setParameter(LiveParameter::Resonance, std::numeric_limits<float>::quiet_NaN()));
    CHECK_FALSE(controller.setParameter(static_cast<LiveParameter>(255), 0));
    controller.requestPanic();
    controller.requestPanic();
    release(state);
    REQUIRE(eventually([&] { return controller.snapshot().state == LiveSessionState::Running; }));
    CHECK(state->controls == 1);
    CHECK(state->cutoff == 7500);
    CHECK(state->panics == 1);
    controller.requestStop();
    REQUIRE(eventually([&] { return terminal(controller.snapshot()); }));
    CHECK_FALSE(controller.setParameter(LiveParameter::GainDb, -18));
}

TEST_CASE("live session startup failure is reported and clean retry is possible") {
    const auto state = std::make_shared<FakeState>();
    state->failPrepare = true;
    LiveSessionController controller(factory(state));
    REQUIRE(controller.start(options()));
    REQUIRE(eventually([&] { return terminal(controller.snapshot()); }));
    CHECK(controller.snapshot().state == LiveSessionState::Failed);
    CHECK(controller.snapshot().reason == "startup_error");
    CHECK(controller.snapshot().error == "generated startup failure");
    CHECK_FALSE(controller.snapshot().audioStarted);
    CHECK(controller.snapshot().restartAllowed);
    state->failPrepare = false;
    REQUIRE(controller.start(options()));
    REQUIRE(eventually([&] { return controller.snapshot().state == LiveSessionState::Running; }));
    controller.requestStop();
    REQUIRE(eventually([&] { return terminal(controller.snapshot()); }));
    CHECK(state->closes == 2);
}

TEST_CASE("live session contains unknown startup and preactivation reporting failures") {
    const auto state = std::make_shared<FakeState>();
    state->failUnknown = true;
    LiveSessionController controller(factory(state));
    REQUIRE(controller.start(options()));
    REQUIRE(eventually([&] { return terminal(controller.snapshot()); }));
    CHECK(controller.snapshot().error == "Unknown live session failure");
    state->failUnknown = false;
    LiveSessionController reporting(factory(state), [](const LiveSessionDeviceInfo&) {
        throw std::runtime_error("generated output failure");
    });
    REQUIRE(reporting.start(options()));
    REQUIRE(eventually([&] { return terminal(reporting.snapshot()); }));
    CHECK(reporting.snapshot().error == "generated output failure");
    CHECK(state->activations == 0);
    CHECK(state->closes == 2);
}

TEST_CASE("live session stops and reports renderer fault or device disappearance") {
    const auto state = std::make_shared<FakeState>();
    LiveSessionController controller(factory(state));
    REQUIRE(controller.start(options()));
    REQUIRE(eventually([&] { return controller.snapshot().state == LiveSessionState::Running; }));
    state->fault.store(true);
    REQUIRE(eventually([&] { return terminal(controller.snapshot()); }));
    CHECK(controller.snapshot().state == LiveSessionState::Failed);
    CHECK(controller.snapshot().reason == "render_or_input_fault");
    CHECK(controller.snapshot().cleanupComplete);
    state->fault.store(false);
    state->failVerify.store(true);
    REQUIRE(controller.start(options()));
    REQUIRE(eventually([&] { return terminal(controller.snapshot()); }));
    CHECK(controller.snapshot().state == LiveSessionState::Failed);
    CHECK(controller.snapshot().audioStarted);
    CHECK(controller.snapshot().reason == "device_or_runtime_error");
    CHECK(controller.snapshot().error == "generated device disappearance");
}

TEST_CASE("live session incomplete cleanup permanently prevents controller restart") {
    const auto state = std::make_shared<FakeState>();
    state->incompleteClose = true;
    LiveSessionController controller(factory(state));
    REQUIRE(controller.start(options()));
    REQUIRE(eventually([&] { return controller.snapshot().state == LiveSessionState::Running; }));
    controller.requestStop();
    REQUIRE(eventually([&] { return terminal(controller.snapshot()); }));
    CHECK(controller.snapshot().state == LiveSessionState::Failed);
    CHECK(controller.snapshot().reason == "cleanup_incomplete");
    CHECK_FALSE(controller.snapshot().cleanupComplete);
    CHECK_FALSE(controller.snapshot().restartAllowed);
    CHECK_FALSE(controller.start(options()));
    CHECK(state->factories == 1);
    CHECK(state->closes == 1);
}

TEST_CASE("live session destruction joins an active worker and closes backend") {
    const auto state = std::make_shared<FakeState>();
    {
        LiveSessionController controller(factory(state));
        REQUIRE(controller.start(options()));
        REQUIRE(eventually([&] { return controller.snapshot().state == LiveSessionState::Running; }));
    }
    CHECK(state->closes == 1);
    CHECK(state->destroyed == 1);
}

TEST_CASE("live session concurrent UI commands snapshots and stop remain bounded") {
    const auto state = std::make_shared<FakeState>();
    LiveSessionController controller(factory(state));
    REQUIRE(controller.start(options()));
    REQUIRE(eventually([&] { return controller.snapshot().state == LiveSessionState::Running; }));
    std::thread writer([&] {
        for (unsigned i = 0; i < 10000; ++i) {
            static_cast<void>(controller.setParameter(LiveParameter::CutoffHz, 80.0f + static_cast<float>(i % 7900)));
            if (i % 100 == 0) controller.requestPanic();
        }
        controller.requestStop();
    });
    CHECK(eventually([&] { return terminal(controller.snapshot()); }));
    writer.join();
    CHECK(controller.snapshot().state == LiveSessionState::Stopped);
    CHECK(state->closes == 1);
}

TEST_CASE("continuous live watchdog keeps stall checks without a duration deadline") {
    LiveSessionWatchdog watchdog(0, 1, true);
    for (uint64_t i = 0; i < 10000; ++i)
        REQUIRE(watchdog.check(static_cast<double>(i) * 0.5, i) == LiveWatchdogDecision::Continue);
    CHECK(watchdog.check(5001, 9999) == LiveWatchdogDecision::CallbackStalled);
    CHECK_THROWS_AS(LiveSessionWatchdog(0), std::invalid_argument);
    CHECK_THROWS_AS(LiveSessionWatchdog(60, 1, true), std::invalid_argument);
}

TEST_CASE("live session initial preset is applied before audio activation") {
    const auto state = std::make_shared<FakeState>();
    LiveSessionController controller(factory(state));
    auto initial = options();
    initial.initialParameters = {2400, 0.5f, 0.8f};
    REQUIRE(controller.start(initial));
    REQUIRE(eventually([&] { return controller.snapshot().state == LiveSessionState::Running; }));
    CHECK(state->cutoffAtActivation == 2400);
    CHECK(state->controlsAtActivation == 3);
    controller.requestStop();
    REQUIRE(eventually([&] { return terminal(controller.snapshot()); }));
}

TEST_CASE("live session rejects invalid instrument presets before device preparation") {
    const auto state = std::make_shared<FakeState>();
    LiveSessionController controller(factory(state));
    auto invalid = options();
    invalid.instrument = static_cast<LiveInstrument>(99);
    CHECK_FALSE(controller.start(invalid));
    invalid = options();
    invalid.initialSoundParameters = defaultLiveParameterValues();
    invalid.initialParameters = {800, 0.3f, 0.5f};
    CHECK_FALSE(controller.start(invalid));
    invalid.initialParameters.reset();
    (*invalid.initialSoundParameters)[5] = 100; // Acid has no keyboard ADSR.
    CHECK_FALSE(controller.start(invalid));
    invalid.initialSoundParameters = defaultLiveParameterValues();
    (*invalid.initialSoundParameters)[4] = 2; // Triangle is Poly-only.
    CHECK_FALSE(controller.start(invalid));
    invalid.instrument = LiveInstrument::Poly;
    (*invalid.initialSoundParameters)[4] = 1.5f;
    CHECK_FALSE(controller.start(invalid));
    invalid.initialSoundParameters = defaultLiveParameterValues();
    (*invalid.initialSoundParameters)[3] = -12; // Output must agree before activation.
    CHECK_FALSE(controller.start(invalid));
    invalid.initialSoundParameters = defaultLiveParameterValues();
    (*invalid.initialSoundParameters)[11] = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(controller.start(invalid));
    CHECK(state->factories == 0);
    CHECK(state->activations == 0);
}

TEST_CASE("live session admits all Poly preset controls before activation") {
    const auto state = std::make_shared<FakeState>();
    LiveSessionController controller(factory(state));
    auto initial = options();
    initial.instrument = LiveInstrument::Poly;
    initial.initialSoundParameters = defaultLiveParameterValues();
    (*initial.initialSoundParameters)[4] = 3;
    (*initial.initialSoundParameters)[5] = 125;
    (*initial.initialSoundParameters)[7] = 0.4f;
    (*initial.initialSoundParameters)[8] = 800;
    (*initial.initialSoundParameters)[11] = -12;
    REQUIRE(controller.start(initial));
    REQUIRE(eventually([&] { return controller.snapshot().state == LiveSessionState::Running; }));
    CHECK(state->instrument == LiveInstrument::Poly);
    CHECK(state->controlsAtActivation == liveParameterCount);
    for (size_t i = 0; i < liveParameterCount; ++i)
        CHECK(state->valuesAtActivation[i].load() == (*initial.initialSoundParameters)[i]);
    controller.requestStop();
    REQUIRE(eventually([&] { return terminal(controller.snapshot()); }));
}

TEST_CASE("live session parameter acceptance follows the selected instrument across restarts") {
    const auto state = std::make_shared<FakeState>();
    LiveSessionController controller(factory(state));
    REQUIRE(controller.start(options()));
    REQUIRE(eventually([&] { return controller.snapshot().state == LiveSessionState::Running; }));
    CHECK_FALSE(controller.setParameter(LiveParameter::AttackMs, 50));
    CHECK_FALSE(controller.setParameter(LiveParameter::Waveform, 2));
    CHECK(controller.setParameter(LiveParameter::Waveform, 1));
    controller.requestStop();
    REQUIRE(eventually([&] { return terminal(controller.snapshot()); }));
    auto poly = options();
    poly.instrument = LiveInstrument::Poly;
    REQUIRE(controller.start(poly));
    REQUIRE(eventually([&] { return controller.snapshot().state == LiveSessionState::Running; }));
    CHECK(controller.setParameter(LiveParameter::AttackMs, 50));
    CHECK(controller.setParameter(LiveParameter::Waveform, 2));
    CHECK_FALSE(controller.setParameter(LiveParameter::Waveform, 2.5f));
    CHECK(eventually([&] { return state->parameterValues[5].load() == 50 &&
                                 state->parameterValues[4].load() == 2; }));
    controller.requestStop();
    REQUIRE(eventually([&] { return terminal(controller.snapshot()); }));
}
