#include "LiveCaptureExport.hpp"

#include "../core/Sha1.hpp"
#include "../io/NativeAudio.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <system_error>
#include <sys/stat.h>
#include <unistd.h>

namespace mam::live {
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;

void requireNewPath(const fs::path& path) {
    std::error_code error;
    const auto status = fs::symlink_status(path, error);
    if (error && error != std::errc::no_such_file_or_directory)
        throw fs::filesystem_error("Cannot inspect capture destination", path, error);
    if (fs::exists(status))
        throw std::runtime_error("Capture destination already exists: " + path.string());
}

// A private directory keeps even a failed native writer constructor away from
// user destinations. Hard-link publication below is atomic and refuses an
// existing name, including a symlink created after the initial checks.
struct StagingDirectory {
    fs::path path;
    explicit StagingDirectory(const fs::path& parent) {
        auto pattern = (parent / ".mam-capture-XXXXXX").string();
        const auto* created = ::mkdtemp(pattern.data());
        if (!created) throw std::system_error(errno, std::generic_category(), "Create capture staging directory");
        path = created;
    }
    ~StagingDirectory() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
};

struct Publication {
    fs::path staged, destination;
    bool linked = false, committed = false;

    Publication(fs::path source, fs::path target)
        : staged(std::move(source)), destination(std::move(target)) {}
    void publish() {
        if (::link(staged.c_str(), destination.c_str()) != 0)
            throw std::system_error(errno, std::generic_category(),
                                    "Publish new capture file: " + destination.string());
        linked = true;
    }
    ~Publication() {
        if (!linked || committed) return;
        // Do not delete a different file if another actor replaced our newly
        // published name during a failed transaction.
        struct stat source{}, target{};
        if (::lstat(staged.c_str(), &source) == 0 && ::lstat(destination.c_str(), &target) == 0 &&
            source.st_dev == target.st_dev && source.st_ino == target.st_ino)
            static_cast<void>(::unlink(destination.c_str()));
    }
};

std::string pcmSha1(const std::vector<float>& samples) {
    static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
    if constexpr (std::endian::native == std::endian::little)
        return computeSha1Hex(samples.data(), samples.size() * sizeof(float));
    else {
        std::vector<uint8_t> bytes(samples.size() * sizeof(float));
        for (size_t i = 0; i < samples.size(); ++i) {
            const uint32_t bits = std::bit_cast<uint32_t>(samples[i]);
            for (size_t byte = 0; byte < 4; ++byte)
                bytes[i * 4 + byte] = static_cast<uint8_t>(bits >> (byte * 8));
        }
        return computeSha1Hex(bytes.data(), bytes.size());
    }
}
}

nlohmann::json exportLiveCapture(const AudioHistorySnapshot& snapshot,
                                 const std::filesystem::path& requestedPath,
                                 const nlohmann::json& context) {
    if (!std::isfinite(snapshot.sampleRate) || snapshot.sampleRate < 8000 ||
        snapshot.sampleRate > 192000 || std::floor(snapshot.sampleRate) != snapshot.sampleRate)
        throw std::invalid_argument("Capture requires an integer sample rate from 8 to 192 kHz");
    if (snapshot.endFrame <= snapshot.startFrame || snapshot.interleaved.empty())
        throw std::invalid_argument("No completed audio frames are available to export");
    const uint64_t frames = snapshot.endFrame - snapshot.startFrame;
    if (frames > static_cast<uint64_t>(snapshot.sampleRate * 10) ||
        frames > std::numeric_limits<size_t>::max() / 2 ||
        snapshot.interleaved.size() != static_cast<size_t>(frames) * 2 ||
        snapshot.totalFrames < snapshot.endFrame || snapshot.overwrittenFrames > snapshot.totalFrames)
        throw std::invalid_argument("Capture snapshot has inconsistent stereo frame bounds");
    if (!context.is_object()) throw std::invalid_argument("Capture context must be a JSON object");
    if (!std::all_of(snapshot.interleaved.begin(), snapshot.interleaved.end(),
                     [](float value) { return std::isfinite(value); }))
        throw std::invalid_argument("Capture contains nonfinite audio samples");
    if (requestedPath.empty() || requestedPath.string().find('\0') != std::string::npos ||
        requestedPath.filename().empty() || requestedPath.stem().empty() ||
        (requestedPath.extension() != ".wav" && requestedPath.extension() != ".WAV"))
        throw std::invalid_argument("Choose a new .wav capture filename");
    const auto wavPath = fs::absolute(requestedPath).lexically_normal();
    auto metadataPath = wavPath;
    metadataPath.replace_extension(".json");
    if (!fs::is_directory(wavPath.parent_path()))
        throw std::invalid_argument("Capture destination directory does not exist");
    requireNewPath(wavPath);
    requireNewPath(metadataPath);

    std::array<double, 2> peaks{}, squares{};
    for (size_t i = 0; i < snapshot.interleaved.size(); ++i) {
        const auto channel = i % 2;
        const double value = snapshot.interleaved[i];
        peaks[channel] = std::max(peaks[channel], std::abs(value));
        squares[channel] += value * value;
    }
    Json channels = Json::array();
    for (size_t channel = 0; channel < 2; ++channel)
        channels.push_back({{"channel", channel + 1}, {"peak", peaks[channel]},
                            {"rms", std::sqrt(squares[channel] / static_cast<double>(frames))}});
    Json manifest = {
        {"schema_version", 1}, {"status", "exported"},
        {"wav_path", wavPath.string()}, {"metadata_path", metadataPath.string()},
        {"sample_rate", snapshot.sampleRate}, {"sample_rate_unit", "Hz"}, {"channels", 2},
        {"sample_format", "Float32"}, {"frames", frames},
        {"duration_seconds", static_cast<double>(frames) / snapshot.sampleRate},
        {"start_frame", snapshot.startFrame}, {"end_frame", snapshot.endFrame},
        {"total_captured_frames", snapshot.totalFrames},
        {"overwritten_frames", snapshot.overwrittenFrames}, {"dropped_capture_frames", snapshot.droppedFrames},
        {"capture_faulted", snapshot.captureFaulted}, {"snapshot_attempts", snapshot.snapshotAttempts},
        {"capture_point", "post-output software PCM; not a recording of the hardware output"},
        {"pcm_sha1", pcmSha1(snapshot.interleaved)},
        {"hash_representation", "little-endian interleaved stereo Float32; identity check, not a security signature"},
        {"levels", std::move(channels)}, {"context", context}
    };
    // Serialization can reject malformed context strings before creating files.
    const auto text = manifest.dump(2) + '\n';
    StagingDirectory staging(wavPath.parent_path());
    const auto stagedWav = staging.path / "audio.wav";
    const auto stagedMetadata = staging.path / "metadata.json";
    {
        mam::FloatWaveWriter writer(stagedWav, static_cast<uint32_t>(snapshot.sampleRate), 2);
        writer.append(snapshot.interleaved);
        writer.close();
    }
    {
        std::ofstream file(stagedMetadata, std::ios::binary | std::ios::out);
        file.exceptions(std::ios::failbit | std::ios::badbit);
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
        file.close();
    }
    Publication wav(stagedWav, wavPath), metadata(stagedMetadata, metadataPath);
    wav.publish();
    metadata.publish(); // The sidecar marks a complete, successful export pair.
    wav.committed = metadata.committed = true;
    return manifest;
}

} // namespace mam::live
