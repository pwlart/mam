#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>
#include <vector>

namespace mam::live {

struct AudioHistorySnapshot {
    std::vector<float> interleaved;
    double sampleRate = 0;
    uint64_t startFrame = 0, endFrame = 0; // Half-open successful-capture frame range.
    uint64_t totalFrames = 0, overwrittenFrames = 0, droppedFrames = 0;
    uint32_t snapshotAttempts = 0;
    bool captureFaulted = false;
};

class AudioHistoryBusy final : public std::runtime_error {
public:
    AudioHistoryBusy();
};

// One audio producer writes complete interleaved stereo blocks. Any number of
// control readers may snapshot concurrently. Construction/destruction require
// all callers stopped. There is no reset operation during an active session.
// The default ring owns twelve seconds, exporting the latest ten; the extra
// two seconds let readers copy an immutable recent window without holding up
// audio. A sufficiently delayed reader fails explicitly after three attempts.
class AudioHistory {
public:
    explicit AudioHistory(double sampleRate, double historySeconds = 10,
                          double marginSeconds = 2);
    ~AudioHistory();
    AudioHistory(const AudioHistory&) = delete;
    AudioHistory& operator=(const AudioHistory&) = delete;

    // No allocation, locks, waiting or I/O. Called by exactly one producer.
    // A malformed/overflowing block latches a capture-only fault; subsequent
    // writes are counted as dropped and prior complete history remains valid.
    // This return value must not stop audio playback.
    bool write(std::span<const float> interleavedStereo, uint32_t frames) noexcept;

    // Control thread only: allocates a detached Float32 snapshot. A snapshot
    // never includes an incomplete writer block or mixed frame generations.
    // Throws AudioHistoryBusy if all three copies raced ring reuse; allocation
    // failure is also a control-side error, never a callback operation.
    AudioHistorySnapshot snapshot() const;
    // Copy at most maxFrames of the latest retained output. Large requests are
    // capped by the configured history; zero is rejected. This keeps frequent
    // visualization reads small without changing the full export window.
    AudioHistorySnapshot snapshotRecent(uint64_t maxFrames) const;

    double sampleRate() const noexcept { return sampleRate_; }
    uint64_t capacityFrames() const noexcept { return capacityFrames_; }
    uint64_t historyFrames() const noexcept { return historyFrames_; }
    uint64_t capturedFrames() const noexcept { return completedFrames_.load(std::memory_order_seq_cst); }
    uint64_t droppedFrames() const noexcept { return droppedFrames_.load(std::memory_order_relaxed); }
    bool captureFaulted() const noexcept { return captureFaulted_.load(std::memory_order_acquire); }

private:
    friend struct AudioHistoryTestAccess;
    struct Slot {
        // Sequence 0 means unavailable/in-progress. Otherwise the slot owns
        // absolute frame sequence-1, with both Float32 channels in one word.
        std::atomic<uint64_t> sequence{0};
        std::atomic<uint64_t> stereo{0};
    };
    static_assert(std::atomic<uint64_t>::is_always_lock_free);
    static_assert(std::atomic<bool>::is_always_lock_free);
    void drop(uint32_t frames) noexcept;

    const double sampleRate_;
    const uint64_t historyFrames_, capacityFrames_;
    std::unique_ptr<Slot[]> slots_;
    uint64_t nextFrame_ = 0; // Producer-owned; only completedFrames_ is shared.
    std::atomic<uint64_t> completedFrames_{0}, droppedFrames_{0};
    std::atomic<bool> captureFaulted_{false};
};

} // namespace mam::live
