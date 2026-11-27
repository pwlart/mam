#pragma once

#include "LiveMidiOptions.hpp"
#include "LiveMidiRenderer.hpp"
#include "LiveParameters.hpp"
#include "LiveVisualization.hpp"
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace mam::live {

enum class LiveSessionState { Idle, Preparing, Running, Stopping, Stopped, Failed };

struct LiveSessionDeviceInfo {
    std::string outputName, outputUid, sourceName;
    double sampleRate = 0;
    uint32_t bufferFrames = 0, outputChannels = 0, maximumCallbackFrames = 0;
};

struct LiveSessionMetrics {
    bool rendererAvailable = false;
    LiveMidiStats renderer;
    uint64_t completedAudioCallbacks = 0, callbackComputeBudgetExceeded = 0, platformFaults = 0;
    double maximumCallbackComputeSeconds = 0;
};

struct LiveSessionCleanupIssue {
    // Backend-supplied operation names have static lifetime.
    const char* operation = "";
    int32_t status = 0;
};

struct LiveSessionCleanup {
    bool audioQuiescent = true, midiQuiescent = true, contextRetained = false;
    std::array<LiveSessionCleanupIssue, 8> issues{};
    uint32_t issueCount = 0;
    bool complete() const noexcept {
        return audioQuiescent && midiQuiescent && !contextRetained && issueCount == 0;
    }
};

struct LiveSessionSnapshot {
    LiveSessionState state = LiveSessionState::Idle;
    std::string error, reason;
    bool restartAllowed = true, audioStarted = false, cleanupComplete = true;
    double sampleRate = 0, elapsedSeconds = 0;
    uint32_t bufferFrames = 0;
    LiveMidiStats stats, beforeShutdown;
    LiveSessionDeviceInfo device;
    LiveSessionMetrics metrics;
    LiveSessionCleanup cleanup;
    uint64_t captureFrames = 0, captureTotalFrames = 0, captureDroppedFrames = 0;
    double captureSampleRate = 0;
    bool captureFaulted = false;
};

struct LiveCapturedAudio {
    AudioHistorySnapshot audio;
    LiveSessionSnapshot state;
    LiveMidiOptions options;
};

// Every backend method runs on one owned control worker, never the UI/audio
// thread. close() must disable callbacks and account for retained ownership;
// an incomplete close permanently prevents reuse of this controller.
class LiveSessionBackend {
public:
    virtual ~LiveSessionBackend() = default;
    virtual LiveSessionDeviceInfo prepare(const LiveMidiOptions&) = 0;
    virtual void activate() = 0;
    virtual void verifySelection() = 0;
    virtual LiveSessionMetrics metrics() const = 0;
    virtual std::shared_ptr<const AudioHistory> audioHistory() const { return {}; }
    virtual bool setParameter(LiveParameter, float) = 0;
    virtual bool setParameterTracked(LiveParameter parameter, float value, uint32_t) {
        return setParameter(parameter, value);
    }
    virtual void panic() = 0;
    virtual LiveSessionCleanup close() noexcept = 0;
};

using LiveSessionBackendFactory = std::function<std::unique_ptr<LiveSessionBackend>()>;
// Optional CLI reporting hook: runs before activation, may throw to cancel it.
// Never called from a callback or while audio is active.
using LiveSessionPreparedHook = std::function<void(const LiveSessionDeviceInfo&)>;
std::unique_ptr<LiveSessionBackend> makeNativeLiveSessionBackend();

class LiveSessionController {
public:
    explicit LiveSessionController(LiveSessionBackendFactory factory = makeNativeLiveSessionBackend,
                                   LiveSessionPreparedHook preparedHook = {});
    // Requests stop and joins. Destruction may wait on OS teardown; callers
    // should observe a terminal snapshot before destroying on a UI thread.
    ~LiveSessionController();
    LiveSessionController(const LiveSessionController&) = delete;
    LiveSessionController& operator=(const LiveSessionController&) = delete;

    // No device service runs on the caller. seconds=0 is continuous service
    // mode; the CLI retains its separate 1..300-second validation.
    bool start(const LiveMidiOptions&);
    void requestStop();
    void requestPanic();
    // Latest-value controls coalesce until the worker forwards them; MIDI
    // note events remain on their separate bounded inbox.
    bool setParameter(LiveParameter, float);
    // Nonzero token identifies the admitted GUI command within this session.
    // Renderer telemetry confirms consumption; zero means rejection.
    uint32_t setParameterTracked(LiveParameter, float);
    LiveSessionSnapshot snapshot() const;
    // Detaches recent output on a control thread; valid while running or after
    // Stop. A new Start resets history. No backend/device calls or disk writes.
    LiveCapturedAudio capture() const;
    // Copies only a bounded recent FFT window and analyzes after releasing the
    // controller lock. No history is a normal unavailable result, not a fault.
    LiveVisualization visualization() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace mam::live
