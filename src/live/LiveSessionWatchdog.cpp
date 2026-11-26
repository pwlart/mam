#include "LiveSessionWatchdog.hpp"

#include <cmath>
#include <stdexcept>

namespace mam::live {

LiveSessionWatchdog::LiveSessionWatchdog(double durationSeconds, double stallSeconds, bool continuous)
    : duration_(durationSeconds), stall_(stallSeconds), continuous_(continuous) {
    if (!std::isfinite(duration_) ||
        (continuous_ ? duration_ != 0 : (duration_ < 1.0 || duration_ > 300.0)) ||
        !std::isfinite(stall_) || stall_ <= 0.0 || (!continuous_ && stall_ > duration_))
        throw std::invalid_argument("Invalid live-session watchdog interval");
}

LiveWatchdogDecision LiveSessionWatchdog::check(double elapsedSeconds, uint64_t callbackCount) noexcept {
    if (!std::isfinite(elapsedSeconds) || elapsedSeconds < previousElapsed_ ||
        callbackCount < previousCallbacks_)
        return LiveWatchdogDecision::ClockInvalid;
    previousElapsed_ = elapsedSeconds;
    if (callbackCount != previousCallbacks_) {
        previousCallbacks_ = callbackCount;
        lastProgress_ = elapsedSeconds;
    }
    // Absence of progress is failure, even if duration expired at the same poll.
    if (elapsedSeconds - lastProgress_ >= stall_)
        return LiveWatchdogDecision::CallbackStalled;
    if (!continuous_ && elapsedSeconds >= duration_)
        return LiveWatchdogDecision::DurationElapsed;
    return LiveWatchdogDecision::Continue;
}

} // namespace mam::live
