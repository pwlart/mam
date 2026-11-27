#include "ControllerObservation.hpp"

namespace mam::live {

void ControllerObservation::observe(uint8_t status, uint8_t data1, uint8_t data2) noexcept {
    recent[eventCount % recent.size()] = {status, data1, data2};
    ++eventCount;
    if ((status & 0xf0) == 0xb0) cc[data1] = data2;
    if ((status & 0xf0) == 0xe0) bend = data1 | (static_cast<int>(data2) << 7);
}

void ControllerObservationBuffer::publish(const ControllerObservation& frame) noexcept {
    slots_[writer_] = frame;
    writer_ = exchange_.exchange(writer_ | ready, std::memory_order_acq_rel) & ~ready;
}

ControllerObservation ControllerObservationBuffer::read() const noexcept {
    std::lock_guard lock(readers_);
    if (exchange_.load(std::memory_order_acquire) & ready)
        reader_ = exchange_.exchange(reader_, std::memory_order_acq_rel) & ~ready;
    return slots_[reader_];
}

} // namespace mam::live
