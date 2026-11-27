#pragma once

#include "AudioHistory.hpp"
#include <filesystem>
#include <nlohmann/json.hpp>

namespace mam::live {

// Control thread only. Writes the detached post-output snapshot without
// normalization, resampling or integer conversion. The sibling .json records
// sample/frame identity and caller-supplied build/session context. Both output
// names must be new. Disk/serialization errors never reach the audio callback.
// Throws for empty/invalid snapshots or failed publication. The return value is
// the same manifest saved beside the WAV, not an audible-playback verdict.
nlohmann::json exportLiveCapture(const AudioHistorySnapshot& snapshot,
                                 const std::filesystem::path& wavPath,
                                 const nlohmann::json& context);

} // namespace mam::live
