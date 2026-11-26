#include "MidiInbox.hpp"

namespace mam::hardware {

void MidiInbox::accept(void* context, const MidiMessage& message) noexcept {
    static_cast<MidiInbox*>(context)->push(message);
}

void MidiInbox::receive(std::span<const uint8_t> bytes, uint64_t hostTime) noexcept {
    // Assign before acquiring the gate: if a rejected caller is descheduled
    // before it can increment its drop counter, the gap is already visible to
    // subsequent accepted calls. Late/out-of-order admissions reset as well.
    const uint64_t attempt = attempt_.fetch_add(1, std::memory_order_relaxed);
    if (ingress_.test_and_set(std::memory_order_acquire)) {
        droppedInputChunks_.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    if (hasAcceptedAttempt_ && attempt != lastAcceptedAttempt_ + 1) {
        decoder_.reset();
        streamDiscontinuities_.fetch_add(1, std::memory_order_relaxed);
    }
    hasAcceptedAttempt_ = true;
    lastAcceptedAttempt_ = attempt;
    decoder_.feed(bytes, hostTime, &MidiInbox::accept, this);
    const auto& stats = decoder_.stats();
    ignoredSysExBytes_.store(stats.ignoredSysExBytes, std::memory_order_relaxed);
    malformedBytes_.store(stats.malformedBytes, std::memory_order_relaxed);
    interruptedMessages_.store(stats.interruptedMessages, std::memory_order_relaxed);
    ingress_.clear(std::memory_order_release);
}

void MidiInbox::push(const MidiMessage& message) noexcept {
    const size_t head = head_.load(std::memory_order_relaxed);
    const size_t next = (head + 1) % slots_;
    if (next == tail_.load(std::memory_order_acquire)) {
        droppedMessages_.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    buffer_[head] = message;
    head_.store(next, std::memory_order_release);
}

bool MidiInbox::pop(MidiMessage& message) noexcept {
    const size_t tail = tail_.load(std::memory_order_relaxed);
    if (tail == head_.load(std::memory_order_acquire)) return false;
    message = buffer_[tail];
    tail_.store((tail + 1) % slots_, std::memory_order_release);
    return true;
}

} // namespace mam::hardware
