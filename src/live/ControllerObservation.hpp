#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>

namespace mam::live {

struct ControllerKey {
    uint8_t velocity = 0; // Zero means neither physically held nor pedal-sustained.
    bool sustained = false;
};

struct VoicePitch {
    int note = -1;
    bool releasing = false;
};

struct ObservedMidiEvent {
    uint8_t status = 0, data1 = 0, data2 = 0;
};

struct ControllerObservation {
    static constexpr uint8_t unknownCC = 128;
    static constexpr std::size_t eventCapacity = 16;
    ControllerObservation() { cc.fill(unknownCC); }

    std::array<ControllerKey, 128> keys{};
    std::array<uint8_t, 128> cc{};
    int bend = -1; // Last received 14-bit value. No input observed initially.
    std::array<ObservedMidiEvent, eventCapacity> recent{};
    uint64_t eventCount = 0;
    std::array<VoicePitch, 8> voices{};
    uint32_t heldKeys = 0, sustainedKeys = 0, activeVoices = 0;
    uint64_t stolenVoices = 0;
    int activeNote = -1;
    bool sustain = false, amplitudeActive = false;

    void observe(uint8_t status, uint8_t data1, uint8_t data2) noexcept;
};

// Three disjoint slots: audio-owned writer, control-owned reader, exchange.
// Audio always releases a complete block in one exchange, even during a read.
// Readers serialize only with each other. Unread intermediate blocks coalesce.
class ControllerObservationBuffer {
public:
    void publish(const ControllerObservation& frame) noexcept;
    ControllerObservation read() const noexcept;

private:
    static constexpr unsigned ready = 4;
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    std::array<ControllerObservation, 3> slots_{};
    unsigned writer_ = 0;
    mutable std::atomic<unsigned> exchange_{1};
    mutable unsigned reader_ = 2;
    mutable std::mutex readers_;
};

} // namespace mam::live
