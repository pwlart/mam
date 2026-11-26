#pragma once

#include <cstdint>

namespace mam::live {

enum class LiveWatchdogDecision { Continue, DurationElapsed, CallbackStalled, ClockInvalid };

// Pure control-thread policy. elapsedSeconds is steady time since activation;
// callbackCount counts successful nonempty callbacks, never sample positions.
class LiveSessionWatchdog {
public:
    // Continuous mode is explicit; its duration must be zero. It retains the
    // same callback-progress watchdog and requires an external stop request.
    explicit LiveSessionWatchdog(double durationSeconds, double stallSeconds = 1.0,
                                 bool continuous = false);
    LiveWatchdogDecision check(double elapsedSeconds, uint64_t callbackCount) noexcept;

private:
    double duration_;
    double stall_;
    bool continuous_;
    double previousElapsed_ = 0;
    double lastProgress_ = 0;
    uint64_t previousCallbacks_ = 0;
};

} // namespace mam::live
