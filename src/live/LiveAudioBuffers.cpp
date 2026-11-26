#include "LiveAudioBuffers.hpp"

#include <cstddef>
#include <cstring>

namespace mam::live::detail {

bool validLiveAudioBuffer(const AudioBufferList* buffers, uint32_t frames, uint32_t maximumFrames) noexcept {
    if (!buffers || buffers->mNumberBuffers != 1 || frames > maximumFrames) return false;
    const auto& buffer = buffers->mBuffers[0];
    return buffer.mNumberChannels == 2 && (buffer.mData || frames == 0) &&
        reinterpret_cast<uintptr_t>(buffer.mData) % alignof(float) == 0 &&
        buffer.mDataByteSize >= static_cast<uint64_t>(frames) * 2 * sizeof(float);
}

void silenceLiveAudioBuffers(AudioBufferList* buffers) noexcept {
    if (!buffers) return;
    for (uint32_t index = 0; index < buffers->mNumberBuffers; ++index) {
        auto& buffer = buffers->mBuffers[index];
        if (buffer.mData) std::memset(buffer.mData, 0, buffer.mDataByteSize);
    }
}

} // namespace mam::live::detail
