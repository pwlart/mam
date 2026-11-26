#pragma once

#include "MidiDecoder.hpp"
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>

namespace mam::hardware {

// Monitoring only: concurrent input chunks are admitted with a single try-gate,
// never by waiting. One consumer pops complete messages in accepted byte order.
// A full ring drops complete messages and counts them. A contended input drops
// its entire chunk; the next nonconsecutive accepted chunk resets stream state.
// This is not the synth's SPSC command queue and promises no audio deadline.
class MidiInbox {
public:
    static constexpr size_t capacity() noexcept { return slots_ - 1; }
    void receive(std::span<const uint8_t> bytes, uint64_t hostTime) noexcept;
    bool pop(MidiMessage& message) noexcept;
    uint64_t droppedMessages() const noexcept { return droppedMessages_.load(std::memory_order_relaxed); }
    uint64_t droppedInputChunks() const noexcept { return droppedInputChunks_.load(std::memory_order_relaxed); }
    uint64_t ignoredSysExBytes() const noexcept { return ignoredSysExBytes_.load(std::memory_order_relaxed); }
    uint64_t malformedBytes() const noexcept { return malformedBytes_.load(std::memory_order_relaxed); }
    uint64_t interruptedMessages() const noexcept { return interruptedMessages_.load(std::memory_order_relaxed); }
    uint64_t streamDiscontinuities() const noexcept { return streamDiscontinuities_.load(std::memory_order_relaxed); }

private:
    // Allows the deterministic test to hold an ingress callback at the gate.
    friend struct MidiInboxTestAccess;
    static constexpr size_t slots_ = 1024;
    static void accept(void* context, const MidiMessage& message) noexcept;
    void push(const MidiMessage& message) noexcept;

    static_assert(std::atomic<size_t>::is_always_lock_free);
    static_assert(std::atomic<uint64_t>::is_always_lock_free);
    std::array<MidiMessage, slots_> buffer_{};
    std::atomic<size_t> head_{0};
    std::atomic<size_t> tail_{0};
    std::atomic_flag ingress_ = ATOMIC_FLAG_INIT;
    std::atomic<uint64_t> attempt_{0};
    uint64_t lastAcceptedAttempt_ = 0;
    bool hasAcceptedAttempt_ = false;
    MidiDecoder decoder_;
    std::atomic<uint64_t> droppedMessages_{0};
    std::atomic<uint64_t> droppedInputChunks_{0};
    std::atomic<uint64_t> ignoredSysExBytes_{0};
    std::atomic<uint64_t> malformedBytes_{0};
    std::atomic<uint64_t> interruptedMessages_{0};
    std::atomic<uint64_t> streamDiscontinuities_{0};
};

} // namespace mam::hardware
