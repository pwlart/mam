#include "LiveSessionController.hpp"
#include "LiveSessionWatchdog.hpp"

#include <chrono>
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <limits>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>

namespace mam::live {
namespace {
using Clock = std::chrono::steady_clock;

bool active(LiveSessionState state) noexcept {
    return state == LiveSessionState::Preparing || state == LiveSessionState::Running ||
           state == LiveSessionState::Stopping;
}

void validateOptions(const LiveMidiOptions& options) {
    if (options.sourceUniqueId == 0 || options.outputDeviceId == 0 ||
        !std::isfinite(options.seconds) ||
        (options.seconds != 0 && (options.seconds < 1 || options.seconds > 300)) ||
        options.channel < 1 || options.channel > 16 ||
        !validLiveParameter(LiveParameter::GainDb, options.gainDb) || !options.controls.valid() ||
        !validLiveInstrument(options.instrument))
        throw std::invalid_argument("Live session requires explicit nonzero devices, seconds=0 or 1..300, channel 1..16, gain -60..-6 dB and valid distinct CC routes");
    if (options.initialParameters && options.initialSoundParameters)
        throw std::invalid_argument("Choose one initial live parameter format");
    if (options.initialParameters) {
        for (size_t i = 0; i < options.initialParameters->size(); ++i)
            if (!validLiveParameter(static_cast<LiveParameter>(i), (*options.initialParameters)[i]))
                throw std::invalid_argument("Initial live parameters are outside their declared ranges");
    }
    if (options.initialSoundParameters) {
        const auto defaults = defaultLiveParameterValues();
        for (size_t i = 0; i < options.initialSoundParameters->size(); ++i) {
            const auto parameter = static_cast<LiveParameter>(i);
            const float value = (*options.initialSoundParameters)[i];
            if (parameterSupported(options.instrument, parameter)) {
                if (!validLiveParameter(options.instrument, parameter, value))
                    throw std::invalid_argument("Initial sound parameters are invalid for the selected instrument");
            } else if (value != defaults[i]) {
                throw std::invalid_argument("Inactive instrument parameters must retain their defaults");
            }
        }
        if ((*options.initialSoundParameters)[static_cast<size_t>(LiveParameter::GainDb)] != options.gainDb)
            throw std::invalid_argument("Initial sound output gain must match session gain");
    }
}

bool faulty(const LiveSessionMetrics& metrics) noexcept {
    const auto& s = metrics.renderer;
    return metrics.platformFaults != 0 || s.faults != 0 || s.droppedMessages != 0 ||
           s.droppedInputChunks != 0 || s.streamDiscontinuities != 0 ||
           s.malformedBytes != 0 || s.interruptedMessages != 0;
}
}

struct LiveSessionController::Impl {
    LiveSessionBackendFactory factory;
    LiveSessionPreparedHook preparedHook;
    mutable std::mutex mutex;
    std::condition_variable wake;
    std::thread worker;
    LiveSessionSnapshot status;
    bool stop = false, panic = false;
    LiveInstrument instrument = LiveInstrument::Acid;
    std::shared_ptr<const AudioHistory> history;
    LiveMidiOptions captureOptions;
    struct Control { float value; uint32_t revision; };
    std::array<std::optional<Control>, liveParameterCount> pending{};
    uint32_t controlRevision = 0;

    Impl(LiveSessionBackendFactory create, LiveSessionPreparedHook hook)
        : factory(std::move(create)), preparedHook(std::move(hook)) {}

    bool stopping() const {
        std::lock_guard lock(mutex);
        return stop;
    }

    void forwardControls(LiveSessionBackend& backend) {
        std::array<std::optional<Control>, liveParameterCount> controls;
        bool shouldPanic;
        {
            std::lock_guard lock(mutex);
            controls = pending;
            pending.fill(std::nullopt);
            shouldPanic = std::exchange(panic, false);
        }
        for (size_t i = 0; i < controls.size(); ++i) {
            if (controls[i] && !backend.setParameterTracked(static_cast<LiveParameter>(i), controls[i]->value, controls[i]->revision))
                throw std::runtime_error("Backend rejected a validated live parameter");
        }
        if (shouldPanic) backend.panic();
    }

    void run(LiveMidiOptions options) noexcept {
        std::unique_ptr<LiveSessionBackend> backend;
        LiveSessionSnapshot final;
        final.state = LiveSessionState::Stopping;
        final.cleanupComplete = false;
        auto playbackStart = Clock::now();
        bool failed = false;
        final.reason = "stopped";
        try {
            if (!stopping()) {
                backend = factory();
                if (!backend) throw std::runtime_error("Live session backend is unavailable");
                final.device = backend->prepare(options);
                auto preparedHistory = backend->audioHistory();
                final.sampleRate = final.device.sampleRate;
                final.bufferFrames = final.device.bufferFrames;
                {
                    std::lock_guard lock(mutex);
                    status.device = final.device;
                    status.sampleRate = final.sampleRate;
                    status.bufferFrames = final.bufferFrames;
                    history = std::move(preparedHistory);
                }
                if (!stopping() && preparedHook) preparedHook(final.device);
                if (!stopping() && options.initialParameters) {
                    for (size_t i = 0; i < options.initialParameters->size(); ++i)
                        if (!backend->setParameter(static_cast<LiveParameter>(i), (*options.initialParameters)[i]))
                            throw std::runtime_error("Backend rejected an initial live parameter");
                }
                if (!stopping() && options.initialSoundParameters) {
                    for (size_t i = 0; i < options.initialSoundParameters->size(); ++i) {
                        const auto parameter = static_cast<LiveParameter>(i);
                        if (parameterSupported(options.instrument, parameter) &&
                            !backend->setParameter(parameter, (*options.initialSoundParameters)[i]))
                            throw std::runtime_error("Backend rejected an initial sound parameter");
                    }
                }
                if (!stopping()) forwardControls(*backend);
                if (!stopping()) {
                    playbackStart = Clock::now();
                    backend->activate();
                    final.audioStarted = true;
                    {
                        std::lock_guard lock(mutex);
                        status.audioStarted = true;
                        status.state = stop ? LiveSessionState::Stopping : LiveSessionState::Running;
                    }
                    LiveSessionWatchdog watchdog(options.seconds, 1.0, options.seconds == 0);
                    auto nextVerification = playbackStart;
                    while (true) {
                        final.metrics = backend->metrics();
                        final.stats = final.metrics.renderer;
                        const auto now = Clock::now();
                        final.elapsedSeconds = std::chrono::duration<double>(now - playbackStart).count();
                        if (faulty(final.metrics)) {
                            failed = true;
                            final.reason = "render_or_input_fault";
                            break;
                        }
                        if (stopping()) break;
                        const auto decision = watchdog.check(final.elapsedSeconds,
                                                              final.metrics.completedAudioCallbacks);
                        if (decision != LiveWatchdogDecision::Continue) {
                            if (decision == LiveWatchdogDecision::DurationElapsed) {
                                final.reason = "duration_elapsed";
                            } else {
                                failed = true;
                                final.reason = decision == LiveWatchdogDecision::CallbackStalled
                                    ? "audio_callback_stalled" : "invalid_watchdog_clock";
                            }
                            break;
                        }
                        forwardControls(*backend);
                        if (now >= nextVerification) {
                            backend->verifySelection();
                            nextVerification = now + std::chrono::milliseconds(250);
                        }
                        {
                            std::unique_lock lock(mutex);
                            status.stats = final.stats;
                            status.metrics = final.metrics;
                            status.elapsedSeconds = final.elapsedSeconds;
                            wake.wait_for(lock, std::chrono::milliseconds(2), [&] { return stop; });
                        }
                    }
                }
            }
        } catch (const std::exception& error) {
            failed = true;
            final.reason = final.audioStarted ? "device_or_runtime_error" : "startup_error";
            final.error = error.what();
        } catch (...) {
            failed = true;
            final.reason = final.audioStarted ? "device_or_runtime_error" : "startup_error";
            final.error = "Unknown live session failure";
        }
        {
            std::lock_guard lock(mutex);
            status.state = LiveSessionState::Stopping;
        }
        if (backend) {
            try {
                final.metrics = backend->metrics();
                final.beforeShutdown = final.metrics.renderer;
            } catch (...) {
                failed = true;
                if (final.error.empty()) final.error = "Cannot obtain pre-shutdown telemetry";
            }
            final.cleanup = backend->close();
            try {
                final.metrics = backend->metrics();
                final.stats = final.metrics.renderer;
                if (faulty(final.metrics)) {
                    failed = true;
                    if (final.reason == "stopped" || final.reason == "duration_elapsed")
                        final.reason = "final_render_or_input_fault";
                }
            } catch (...) {
                failed = true;
                if (final.error.empty()) final.error = "Cannot obtain final telemetry";
            }
            // Destruction finishes before terminal publication. No join waits
            // on a backend destructor after the UI sees Stopped/Failed.
            backend.reset();
        }
        final.cleanupComplete = final.cleanup.complete();
        final.restartAllowed = final.cleanupComplete;
        if (!final.cleanupComplete) {
            failed = true;
            final.reason = "cleanup_incomplete";
            if (final.error.empty()) final.error = "Device cleanup was incomplete; quit before another session";
        }
        final.elapsedSeconds = std::chrono::duration<double>(Clock::now() - playbackStart).count();
        final.state = failed ? LiveSessionState::Failed : LiveSessionState::Stopped;
        // This is the worker's last access to its owner.
        std::lock_guard lock(mutex);
        status = std::move(final);
    }
};

LiveSessionController::LiveSessionController(LiveSessionBackendFactory factory,
                                             LiveSessionPreparedHook preparedHook)
    : impl_(std::make_unique<Impl>(std::move(factory), std::move(preparedHook))) {
    if (!impl_->factory) throw std::invalid_argument("Live session backend factory is empty");
}

LiveSessionController::~LiveSessionController() {
    requestStop();
    if (impl_->worker.joinable()) impl_->worker.join();
}

bool LiveSessionController::start(const LiveMidiOptions& options) {
    std::lock_guard lock(impl_->mutex);
    if (active(impl_->status.state) || !impl_->status.restartAllowed) return false;
    if (impl_->worker.joinable()) impl_->worker.join();
    try {
        validateOptions(options);
        impl_->status = {};
        impl_->status.state = LiveSessionState::Preparing;
        impl_->status.cleanupComplete = false;
        impl_->stop = false;
        impl_->panic = false;
        impl_->pending.fill(std::nullopt);
        impl_->controlRevision = 0;
        impl_->instrument = options.instrument;
        impl_->history.reset();
        impl_->captureOptions = options;
        impl_->status.stats.instrument = options.instrument;
        impl_->worker = std::thread([self = impl_.get(), options] { self->run(options); });
        return true;
    } catch (const std::exception& error) {
        impl_->status = {};
        impl_->status.state = LiveSessionState::Failed;
        impl_->status.reason = "startup_error";
        impl_->status.error = error.what();
        return false;
    }
}

void LiveSessionController::requestStop() {
    std::lock_guard lock(impl_->mutex);
    if (active(impl_->status.state)) {
        impl_->stop = true;
        impl_->status.state = LiveSessionState::Stopping;
        impl_->wake.notify_all();
    }
}

void LiveSessionController::requestPanic() {
    std::lock_guard lock(impl_->mutex);
    if (impl_->status.state == LiveSessionState::Preparing || impl_->status.state == LiveSessionState::Running)
        impl_->panic = true;
}

bool LiveSessionController::setParameter(LiveParameter parameter, float value) {
    return setParameterTracked(parameter, value) != 0;
}

uint32_t LiveSessionController::setParameterTracked(LiveParameter parameter, float value) {
    if (!validLiveParameter(parameter, value)) return 0;
    std::lock_guard lock(impl_->mutex);
    if (!validLiveParameter(impl_->instrument, parameter, value)) return 0;
    if (impl_->status.state != LiveSessionState::Preparing && impl_->status.state != LiveSessionState::Running)
        return 0;
    if (impl_->controlRevision == std::numeric_limits<uint32_t>::max()) return 0;
    const auto revision = ++impl_->controlRevision;
    impl_->pending[static_cast<size_t>(parameter)] = Impl::Control{value, revision};
    return revision;
}

LiveSessionSnapshot LiveSessionController::snapshot() const {
    std::lock_guard lock(impl_->mutex);
    auto status = impl_->status;
    if (impl_->history) {
        status.captureTotalFrames = impl_->history->capturedFrames();
        status.captureFrames = std::min(status.captureTotalFrames, impl_->history->historyFrames());
        status.captureSampleRate = impl_->history->sampleRate();
        status.captureDroppedFrames = impl_->history->droppedFrames();
        status.captureFaulted = impl_->history->captureFaulted();
    }
    return status;
}

LiveCapturedAudio LiveSessionController::capture() const {
    std::shared_ptr<const AudioHistory> history;
    LiveCapturedAudio result;
    {
        std::lock_guard lock(impl_->mutex);
        history = impl_->history;
        result.state = impl_->status;
        result.options = impl_->captureOptions;
    }
    if (!history) throw std::runtime_error("No audio history is available; start a console session first");
    result.audio = history->snapshot();
    if (result.audio.interleaved.empty()) throw std::runtime_error("No rendered audio has been captured yet");
    result.state.captureFrames = result.audio.endFrame - result.audio.startFrame;
    result.state.captureTotalFrames = result.audio.totalFrames;
    result.state.captureSampleRate = result.audio.sampleRate;
    result.state.captureDroppedFrames = result.audio.droppedFrames;
    result.state.captureFaulted = result.audio.captureFaulted;
    return result;
}

LiveVisualization LiveSessionController::visualization() const {
    std::shared_ptr<const AudioHistory> history;
    {
        std::lock_guard lock(impl_->mutex);
        history = impl_->history;
    }
    if (!history) return {};
    return analyzeLiveVisualization(history->snapshotRecent(visualizationFrameCount(history->sampleRate())));
}

} // namespace mam::live
