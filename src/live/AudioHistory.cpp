#include "AudioHistory.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

namespace mam::live {
namespace {
double checkedRate(double rate) {
    if (!std::isfinite(rate) || rate < 8000 || rate > 192000)
        throw std::invalid_argument("Audio history sample rate must be 8000..192000 Hz");
    return rate;
}

uint64_t framesFor(double rate, double seconds, double maximumSeconds) {
    if (!std::isfinite(seconds) || seconds <= 0 || seconds > maximumSeconds)
        throw std::invalid_argument("Audio history duration is outside its memory bound");
    return std::max(uint64_t{1}, static_cast<uint64_t>(std::ceil(rate * seconds)));
}

uint64_t pack(float left, float right) noexcept {
    return static_cast<uint64_t>(std::bit_cast<uint32_t>(left)) |
           (static_cast<uint64_t>(std::bit_cast<uint32_t>(right)) << 32);
}
}

AudioHistoryBusy::AudioHistoryBusy()
    : std::runtime_error("Audio history changed during snapshot; retry export") {}

AudioHistory::AudioHistory(double sampleRate, double historySeconds, double marginSeconds)
    : sampleRate_(checkedRate(sampleRate)),
      historyFrames_(framesFor(sampleRate_, historySeconds, 10)),
      capacityFrames_(historyFrames_ + framesFor(sampleRate_, marginSeconds, 2)),
      slots_(std::make_unique<Slot[]>(capacityFrames_)) {}

AudioHistory::~AudioHistory() = default;

void AudioHistory::drop(uint32_t frames) noexcept {
    // Only the audio producer changes this counter, so a saturating load/store
    // needs no compare-exchange loop in a callback.
    const auto old = droppedFrames_.load(std::memory_order_relaxed);
    droppedFrames_.store(old > std::numeric_limits<uint64_t>::max() - frames
        ? std::numeric_limits<uint64_t>::max() : old + frames, std::memory_order_relaxed);
    captureFaulted_.store(true, std::memory_order_release);
}

bool AudioHistory::write(std::span<const float> samples, uint32_t frames) noexcept {
    if (captureFaulted_.load(std::memory_order_relaxed)) { drop(frames); return false; }
    if (frames > 65536 || samples.size() < static_cast<size_t>(frames) * 2 ||
        nextFrame_ > std::numeric_limits<uint64_t>::max() - frames) {
        drop(frames);
        return false;
    }
    if (frames == 0) return true;
    for (uint32_t offset = 0; offset < frames; ++offset) {
        const uint64_t frame = nextFrame_ + offset;
        auto& slot = slots_[frame % capacityFrames_];
        // All three stores and all reader slot loads are sequentially
        // consistent. If a reader sees the same expected sequence on either
        // side of its stereo load, no later-generation stereo store can lie
        // between them without the preceding invalidation becoming visible.
        // The packed channels are atomic too: this is not a plain-data seqlock
        // with an otherwise undefined C++ data race.
        slot.sequence.store(0, std::memory_order_seq_cst);
        slot.stereo.store(pack(samples[static_cast<size_t>(offset) * 2],
                               samples[static_cast<size_t>(offset) * 2 + 1]),
                          std::memory_order_seq_cst);
        slot.sequence.store(frame + 1, std::memory_order_seq_cst);
    }
    nextFrame_ += frames;
    // No reader can select an unfinished block as its ending frame.
    completedFrames_.store(nextFrame_, std::memory_order_seq_cst);
    return true;
}

AudioHistorySnapshot AudioHistory::snapshot() const {
    return snapshotRecent(historyFrames_);
}

AudioHistorySnapshot AudioHistory::snapshotRecent(uint64_t maxFrames) const {
    if (maxFrames == 0) throw std::invalid_argument("Audio history window must contain at least one frame");
    AudioHistorySnapshot result;
    result.sampleRate = sampleRate_;
    for (uint32_t attempt = 1; attempt <= 3; ++attempt) {
        const auto end = completedFrames_.load(std::memory_order_seq_cst);
        const auto count = std::min({end, historyFrames_, maxFrames});
        const auto start = end - count;
        result.interleaved.resize(static_cast<size_t>(count) * 2);
        bool complete = true;
        for (uint64_t offset = 0; offset < count; ++offset) {
            const uint64_t frame = start + offset;
            const auto& slot = slots_[frame % capacityFrames_];
            const auto before = slot.sequence.load(std::memory_order_seq_cst);
            if (before != frame + 1) { complete = false; break; }
            const auto stereo = slot.stereo.load(std::memory_order_seq_cst);
            const auto after = slot.sequence.load(std::memory_order_seq_cst);
            if (before != after) { complete = false; break; }
            result.interleaved[static_cast<size_t>(offset) * 2] =
                std::bit_cast<float>(static_cast<uint32_t>(stereo));
            result.interleaved[static_cast<size_t>(offset) * 2 + 1] =
                std::bit_cast<float>(static_cast<uint32_t>(stereo >> 32));
        }
        if (complete) {
            result.startFrame = start;
            result.endFrame = result.totalFrames = end;
            result.overwrittenFrames = end > capacityFrames_ ? end - capacityFrames_ : 0;
            result.captureFaulted = captureFaulted();
            // If a fault is visible, its preceding rejected-frame count is
            // visible too. Later producer rejections may advance the counter.
            result.droppedFrames = droppedFrames();
            result.snapshotAttempts = attempt;
            return result;
        }
    }
    throw AudioHistoryBusy();
}

} // namespace mam::live
