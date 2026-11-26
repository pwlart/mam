#include "MidiDecoder.hpp"

namespace mam::hardware {

void MidiDecoder::clearPending() noexcept {
    pendingStatus_ = 0;
    needed_ = 0;
    received_ = 0;
    data1_ = 0;
    data2_ = 0;
    messageTime_ = 0;
}

void MidiDecoder::reset() noexcept {
    clearPending();
    runningStatus_ = 0;
    inSysEx_ = false;
}

void MidiDecoder::begin(uint8_t status, uint64_t hostTime) noexcept {
    clearPending();
    pendingStatus_ = status;
    messageTime_ = hostTime;
    if (status < 0xf0) {
        const auto type = static_cast<uint8_t>(status & 0xf0);
        needed_ = (type == 0xc0 || type == 0xd0) ? 1 : 2;
    } else {
        needed_ = status == 0xf2 ? 2 : 1; // F1/F3 take one data byte.
    }
}

void MidiDecoder::feed(std::span<const uint8_t> bytes, uint64_t hostTime,
                       Sink sink, void* context) noexcept {
    for (const uint8_t byte : bytes) {
        // Real-time messages can occur between any two other bytes, including
        // inside SysEx, without cancelling running status or a partial message.
        if (byte >= 0xf8) {
            if (byte == 0xf9 || byte == 0xfd) {
                ++stats_.malformedBytes;
            } else if (sink) {
                sink(context, MidiMessage{hostTime, byte, 0, 0, 1});
            }
            continue;
        }

        if (byte >= 0x80) {
            if (inSysEx_ && byte == 0xf7) {
                ++stats_.ignoredSysExBytes;
                inSysEx_ = false;
                continue;
            }
            if (inSysEx_) {
                ++stats_.interruptedMessages;
                inSysEx_ = false;
            }
            if (pendingStatus_ != 0) ++stats_.interruptedMessages;
            clearPending();
            if (byte < 0xf0) {
                runningStatus_ = byte;
                begin(byte, hostTime);
                continue;
            }

            // All system-common statuses cancel channel running status.
            runningStatus_ = 0;
            if (byte == 0xf0) {
                inSysEx_ = true;
                ++stats_.ignoredSysExBytes;
            } else if (byte == 0xf1 || byte == 0xf2 || byte == 0xf3) {
                begin(byte, hostTime);
            } else if (byte == 0xf6) {
                if (sink) sink(context, MidiMessage{hostTime, byte, 0, 0, 1});
            } else {
                // Undefined F4/F5 or an unmatched end-of-exclusive F7.
                ++stats_.malformedBytes;
            }
            continue;
        }

        if (inSysEx_) {
            ++stats_.ignoredSysExBytes;
            continue;
        }
        if (pendingStatus_ == 0) {
            if (runningStatus_ == 0) {
                ++stats_.malformedBytes;
                continue;
            }
            // A running-status message begins with its first data byte.
            begin(runningStatus_, hostTime);
        }
        if (received_ == 0) data1_ = byte;
        else data2_ = byte;
        ++received_;
        if (received_ == needed_) {
            if (sink) sink(context, MidiMessage{messageTime_, pendingStatus_, data1_, data2_,
                                               static_cast<uint8_t>(needed_ + 1)});
            clearPending();
        }
    }
}

} // namespace mam::hardware
