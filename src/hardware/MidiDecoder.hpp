#pragma once

#include <cstdint>
#include <span>

namespace mam::hardware {

// Raw MIDI 1.0 bytes. size includes the status byte; hostTime is an opaque
// caller-supplied timestamp, not a frame index or a latency measurement.
struct MidiMessage {
    uint64_t hostTime = 0;
    uint8_t status = 0;
    uint8_t data1 = 0;
    uint8_t data2 = 0;
    uint8_t size = 0;
};

// Stateful, single-owner decoder. It keeps at most two data bytes and never
// stores SysEx payload. The sink must be noexcept; feed itself performs no I/O
// or allocation. A MIDI note-on with zero velocity retains its original bytes.
class MidiDecoder {
public:
    using Sink = void (*)(void*, const MidiMessage&) noexcept;
    struct Stats {
        uint64_t ignoredSysExBytes = 0; // Includes F0/F7, excludes real-time bytes.
        uint64_t malformedBytes = 0;   // Orphan data and undefined statuses.
        uint64_t interruptedMessages = 0; // A new status interrupted a partial message/SysEx.
    };

    void feed(std::span<const uint8_t> bytes, uint64_t hostTime,
              Sink sink, void* context) noexcept;
    // Clears running status, partial messages and SysEx state; preserves stats.
    void reset() noexcept;
    const Stats& stats() const noexcept { return stats_; }

private:
    void clearPending() noexcept;
    void begin(uint8_t status, uint64_t hostTime) noexcept;

    Stats stats_{};
    uint64_t messageTime_ = 0;
    uint8_t runningStatus_ = 0;
    uint8_t pendingStatus_ = 0;
    uint8_t data1_ = 0;
    uint8_t data2_ = 0;
    uint8_t needed_ = 0;
    uint8_t received_ = 0;
    bool inSysEx_ = false;
};

} // namespace mam::hardware
