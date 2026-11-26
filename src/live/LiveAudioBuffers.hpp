#pragma once

#include <CoreAudio/CoreAudioTypes.h>
#include <cstdint>

namespace mam::live::detail {

// Validate a CoreAudio-owned callback view before constructing a Float32 span.
bool validLiveAudioBuffer(const AudioBufferList* buffers, uint32_t frames, uint32_t maximumFrames) noexcept;

// Silence the complete supplied storage, including an oversized callback's tail.
// CoreAudio owns/validates the list's storage and byte capacities. Failure-path
// clearing is proportional to the supplied capacity, not the prepared capacity.
void silenceLiveAudioBuffers(AudioBufferList* buffers) noexcept;

} // namespace mam::live::detail
