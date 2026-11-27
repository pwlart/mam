#include "LiveMidiSession.hpp"
#include "LiveMidiRenderer.hpp"
#include "LiveSessionController.hpp"
#include "../hardware/ProcessMidiClient.hpp"
#include "LiveAudioBuffers.hpp"

#include <AudioToolbox/AudioToolbox.h>
#include <AudioUnit/AudioUnit.h>
#include <CoreAudio/CoreAudio.h>
#include <CoreMIDI/CoreMIDI.h>
#include <mach/mach_time.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstddef>
#include <cstring>
#include <memory>
#include <ostream>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace mam::live {
namespace {
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;
constexpr UInt32 maximumPropertyBytes = 1024u * 1024u;
constexpr UInt32 maximumCallbackFrames = 16384;

void check(OSStatus status, const char* operation) {
    if (status != noErr)
        throw std::runtime_error(std::string(operation) + " failed: " + std::to_string(status));
}

AudioObjectPropertyAddress property(AudioObjectPropertySelector selector,
                                   AudioObjectPropertyScope scope = kAudioObjectPropertyScopeGlobal) {
    return {selector, scope, kAudioObjectPropertyElementMain};
}

template <typename T>
T readScalar(AudioObjectID device, AudioObjectPropertySelector selector, const char* operation) {
    T value{};
    UInt32 size = sizeof(value);
    const auto address = property(selector);
    check(AudioObjectGetPropertyData(device, &address, 0, nullptr, &size, &value), operation);
    if (size != sizeof(value)) throw std::runtime_error(std::string(operation) + " returned an invalid size");
    return value;
}

std::vector<std::byte> readBytes(AudioObjectID device, const AudioObjectPropertyAddress& address,
                               const char* operation) {
    UInt32 size = 0;
    check(AudioObjectGetPropertyDataSize(device, &address, 0, nullptr, &size), operation);
    if (size > maximumPropertyBytes) throw std::runtime_error(std::string(operation) + " exceeds size limit");
    std::vector<std::byte> bytes(size);
    if (size == 0) return bytes;
    const auto capacity = size;
    check(AudioObjectGetPropertyData(device, &address, 0, nullptr, &size, bytes.data()), operation);
    if (size > capacity) throw std::runtime_error(std::string(operation) + " changed size during query");
    bytes.resize(size);
    return bytes;
}

bool listedDevice(AudioDeviceID selected) {
    const auto bytes = readBytes(kAudioObjectSystemObject, property(kAudioHardwarePropertyDevices), "Audio devices");
    if (bytes.size() % sizeof(AudioDeviceID) != 0) throw std::runtime_error("Invalid audio device list");
    for (size_t offset = 0; offset < bytes.size(); offset += sizeof(AudioDeviceID)) {
        AudioDeviceID candidate{};
        std::memcpy(&candidate, bytes.data() + offset, sizeof(candidate));
        if (candidate == selected) return true;
    }
    return false;
}

struct OwnedCFString {
    CFStringRef value = nullptr;
    ~OwnedCFString() { if (value) CFRelease(value); }
};

std::string utf8(CFStringRef value) {
    if (!value || CFGetTypeID(value) != CFStringGetTypeID()) throw std::runtime_error("Invalid device string");
    const auto maximum = CFStringGetMaximumSizeForEncoding(CFStringGetLength(value), kCFStringEncodingUTF8);
    if (maximum < 0 || maximum >= maximumPropertyBytes) throw std::runtime_error("Device string exceeds size limit");
    std::vector<char> bytes(static_cast<size_t>(maximum) + 1);
    if (!CFStringGetCString(value, bytes.data(), static_cast<CFIndex>(bytes.size()), kCFStringEncodingUTF8))
        throw std::runtime_error("Device string conversion failed");
    return bytes.data();
}

std::string audioString(AudioDeviceID device, AudioObjectPropertySelector selector) {
    OwnedCFString string;
    UInt32 size = sizeof(string.value);
    const auto address = property(selector);
    check(AudioObjectGetPropertyData(device, &address, 0, nullptr, &size, &string.value), "Audio device string");
    if (size != sizeof(string.value)) throw std::runtime_error("Invalid device string property size");
    return utf8(string.value);
}

UInt32 outputChannels(AudioDeviceID device) {
    const auto bytes = readBytes(device, property(kAudioDevicePropertyStreamConfiguration,
        kAudioObjectPropertyScopeOutput), "Output stream configuration");
    constexpr size_t headerBytes = offsetof(AudioBufferList, mBuffers);
    if (bytes.size() < headerBytes) throw std::runtime_error("Truncated output stream configuration");
    UInt32 count = 0;
    std::memcpy(&count, bytes.data(), sizeof(count));
    if (count > (bytes.size() - headerBytes) / sizeof(AudioBuffer))
        throw std::runtime_error("Truncated output stream buffers");
    uint64_t channels = 0;
    for (UInt32 index = 0; index < count; ++index) {
        AudioBuffer buffer{};
        std::memcpy(&buffer, bytes.data() + headerBytes + index * sizeof(AudioBuffer), sizeof(buffer));
        channels += buffer.mNumberChannels;
    }
    if (channels < 2 || channels > 256) throw std::runtime_error("Live MIDI needs a device with 2..256 output channels");
    return static_cast<UInt32>(channels);
}

struct DeviceSnapshot {
    AudioDeviceID id = 0;
    std::string uid;
    std::string name;
    double rate = 0;
    UInt32 bufferFrames = 0;
    UInt32 channels = 0;
};

DeviceSnapshot inspectDevice(AudioDeviceID device) {
    if (!listedDevice(device)) throw std::runtime_error("Selected audio output device is not present");
    if (!readScalar<UInt32>(device, kAudioDevicePropertyDeviceIsAlive, "Audio device alive"))
        throw std::runtime_error("Selected audio output device is not alive");
    DeviceSnapshot result{device, audioString(device, kAudioDevicePropertyDeviceUID),
        audioString(device, kAudioObjectPropertyName),
        readScalar<Float64>(device, kAudioDevicePropertyNominalSampleRate, "Hardware nominal sample rate"),
        readScalar<UInt32>(device, kAudioDevicePropertyBufferFrameSize, "Hardware buffer frames"),
        outputChannels(device)};
    if (!std::isfinite(result.rate) || result.rate < 44100.0 || result.rate > 192000.0)
        throw std::runtime_error("Live MIDI requires the hardware's current rate to be 44100..192000 Hz");
    if (result.bufferFrames == 0 || result.bufferFrames > maximumCallbackFrames)
        throw std::runtime_error("Hardware buffer exceeds live-session limit");
    return result;
}

template <typename T>
T unitProperty(AudioUnit unit, AudioUnitPropertyID selector, AudioUnitScope scope, AudioUnitElement element,
               const char* operation) {
    T value{};
    UInt32 size = sizeof(value);
    check(AudioUnitGetProperty(unit, selector, scope, element, &value, &size), operation);
    if (size != sizeof(value)) throw std::runtime_error(std::string(operation) + " returned an invalid size");
    return value;
}

bool sourcePresent(MIDIEndpointRef source, int32_t uniqueId) {
    SInt32 actual = 0;
    if (MIDIObjectGetIntegerProperty(source, kMIDIPropertyUniqueID, &actual) != noErr || actual != uniqueId) return false;
    SInt32 offline = 0;
    const auto error = MIDIObjectGetIntegerProperty(source, kMIDIPropertyOffline, &offline);
    if ((error != noErr && error != kMIDIUnknownProperty) || (error == noErr && offline != 0)) return false;
    for (ItemCount i = 0, count = MIDIGetNumberOfSources(); i < count; ++i)
        if (MIDIGetSource(i) == source) return true;
    return false;
}

std::string sourceName(MIDIEndpointRef source) {
    OwnedCFString string;
    check(MIDIObjectGetStringProperty(source, kMIDIPropertyDisplayName, &string.value), "MIDI source display name");
    return utf8(string.value);
}

struct State {
    std::shared_ptr<AudioHistory> history;
    std::unique_ptr<LiveMidiRenderer> renderer;
    std::atomic<bool> acceptingMidi{false};
    std::atomic<bool> audioEnabled{false};
    std::atomic<uint32_t> activeMidi{0}, activeAudio{0};
    std::atomic<uint64_t> completedAudioCallbacks{0}, platformFaults{0}, overBudgetCallbacks{0};
    std::atomic<uint64_t> maximumCallbackTicks{0};
    std::atomic_flag audioGate = ATOMIC_FLAG_INIT;
    double sampleRate = 0;
    double secondsPerHostTick = 0;
    UInt32 maxFrames = 0;
};
static_assert(std::atomic<uint64_t>::is_always_lock_free);
static_assert(std::atomic<uint32_t>::is_always_lock_free);
static_assert(std::atomic<bool>::is_always_lock_free);

struct AudioContext { std::shared_ptr<State> state; };

void receiveMidi(const std::shared_ptr<State>& state, const MIDIPacketList* packets) noexcept {
    state->activeMidi.fetch_add(1);
    if (state->acceptingMidi.load() && packets && state->renderer) {
        const MIDIPacket* packet = &packets->packet[0];
        for (UInt32 i = 0; i < packets->numPackets; ++i) {
            state->renderer->receive({packet->data, packet->length}, packet->timeStamp);
            packet = MIDIPacketNext(packet);
        }
    }
    state->activeMidi.fetch_sub(1);
}

OSStatus renderAudio(void* refCon, AudioUnitRenderActionFlags* flags, const AudioTimeStamp*,
                     UInt32, UInt32 frames, AudioBufferList* buffers) noexcept {
    auto& state = *static_cast<AudioContext*>(refCon)->state;
    state.activeAudio.fetch_add(1);
    const auto begin = mach_absolute_time();
    const bool admitted = !state.audioGate.test_and_set(std::memory_order_acquire);
    const bool validBuffer = detail::validLiveAudioBuffer(buffers, frames, state.maxFrames);
    bool failed = !admitted || !validBuffer || !state.renderer;
    if (!failed && state.audioEnabled.load()) {
        failed = !state.renderer->renderBlock(
            {static_cast<float*>(buffers->mBuffers[0].mData), static_cast<size_t>(frames) * 2}, frames);
    } else {
        detail::silenceLiveAudioBuffers(buffers);
        if (flags) *flags |= kAudioUnitRenderAction_OutputIsSilence;
    }
    if (failed) {
        state.platformFaults.fetch_add(1, std::memory_order_relaxed);
        if (state.renderer) state.renderer->requestStop();
        detail::silenceLiveAudioBuffers(buffers);
        if (flags) *flags |= kAudioUnitRenderAction_OutputIsSilence;
    }
    const auto elapsedTicks = mach_absolute_time() - begin;
    if (admitted) {
        // Only the admitted callback writes this maximum; control only reads it.
        if (elapsedTicks > state.maximumCallbackTicks.load(std::memory_order_relaxed))
            state.maximumCallbackTicks.store(elapsedTicks, std::memory_order_relaxed);
        state.audioGate.clear(std::memory_order_release);
    }
    if (frames != 0 && static_cast<double>(elapsedTicks) * state.secondsPerHostTick > static_cast<double>(frames) / state.sampleRate)
        state.overBudgetCallbacks.fetch_add(1, std::memory_order_relaxed);
    // A device repeatedly calling with no frames has made no audible progress.
    // Failures are counted separately; neither can keep the watchdog alive.
    if (!failed && frames != 0 && state.audioEnabled.load())
        state.completedAudioCallbacks.fetch_add(1, std::memory_order_relaxed);
    state.activeAudio.fetch_sub(1);
    if (!failed) return noErr;
    if (frames > state.maxFrames) return kAudioUnitErr_TooManyFramesToProcess;
    if (validBuffer) return kAudioUnitErr_CannotDoInCurrentContext;
    return kAudio_ParamError;
}

struct Connection {
    std::shared_ptr<State> state = std::make_shared<State>();
    std::unique_ptr<AudioContext> context = std::make_unique<AudioContext>(AudioContext{state});
    AudioUnit unit = nullptr;
    MIDIPortRef port = 0;
    MIDIEndpointRef source = 0;
    bool midiConnected = false;
    bool audioInitialized = false;
    bool audioStartAttempted = false;
    bool closed = false;

    LiveSessionCleanup cleanup;

    ~Connection() { close(); }
    Connection() = default;
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    LiveSessionCleanup close() noexcept {
        if (closed) return cleanup;
        closed = true;
        state->acceptingMidi.store(false);
        state->audioEnabled.store(false);
        if (state->renderer) state->renderer->requestStop();
        auto remember = [&](const char* operation, OSStatus error) {
            if (error != noErr && cleanup.issueCount < cleanup.issues.size())
                cleanup.issues[cleanup.issueCount++] = {operation, error};
        };
        if (midiConnected) {
            remember("MIDIPortDisconnectSource", MIDIPortDisconnectSource(port, source));
            midiConnected = false;
        }
        if (port) { remember("MIDIPortDispose", MIDIPortDispose(port)); port = 0; }
        bool disposed = true;
        if (unit) {
            if (audioStartAttempted) remember("AudioOutputUnitStop", AudioOutputUnitStop(unit));
            if (audioInitialized) remember("AudioUnitUninitialize", AudioUnitUninitialize(unit));
            const auto error = AudioComponentInstanceDispose(unit);
            remember("AudioComponentInstanceDispose", error);
            disposed = error == noErr;
            unit = nullptr;
        }
        const auto deadline = Clock::now() + std::chrono::seconds(1);
        while ((state->activeAudio.load() != 0 || state->activeMidi.load() != 0) && Clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        cleanup.audioQuiescent = state->activeAudio.load() == 0;
        cleanup.midiQuiescent = state->activeMidi.load() == 0;
        if (!disposed || !cleanup.audioQuiescent) {
            // A failed disposal must not free a raw callback refcon. Retain it
            // until process exit and quarantine native sessions process-wide.
            // The disabled gate forces silence if the platform invokes it again.
            static_cast<void>(context.release());
            cleanup.contextRetained = true;
        } else {
            context.reset();
        }
        return cleanup;
    }
};

// Lock-free atomics are signal-safe and also publish across the CLI worker.
std::atomic<bool> interrupted{false};
void interruptLive(int) { interrupted.store(true, std::memory_order_relaxed); }

struct InterruptScope {
    using Handler = void (*)(int);
    Handler previous = SIG_ERR;
    InterruptScope() {
        interrupted.store(false, std::memory_order_relaxed);
        previous = std::signal(SIGINT, interruptLive);
        if (previous == SIG_ERR) throw std::runtime_error("Cannot install live-session interrupt handler");
    }
    ~InterruptScope() { if (previous != SIG_ERR) std::signal(SIGINT, previous); }
};

void emit(std::ostream& output, Json record) {
    record["schema_version"] = 1;
    output << record.dump() << '\n';
    output.flush();
    if (!output) throw std::runtime_error("Live-session report output failed");
}

void validate(const LiveMidiOptions& options) {
    if (options.sourceUniqueId == 0 || options.outputDeviceId == kAudioObjectUnknown ||
        !std::isfinite(options.seconds) || options.seconds < 1.0 || options.seconds > 300.0 ||
        options.channel < 1 || options.channel > 16 ||
        !std::isfinite(options.gainDb) || options.gainDb < -60.0f || options.gainDb > -6.0f)
        throw std::invalid_argument("Live MIDI needs explicit nonzero source/output IDs, 1..300 seconds, channel 1..16 and gain -60..-6 dB");
    if (!options.controls.valid())
        throw std::invalid_argument("Live MIDI CC routes must be unique numbers from 0..119 excluding sustain CC64");
}

AudioStreamBasicDescription prepareAudio(Connection& connection, const DeviceSnapshot& device) {
    AudioComponentDescription description{};
    description.componentType = kAudioUnitType_Output;
    description.componentSubType = kAudioUnitSubType_HALOutput;
    description.componentManufacturer = kAudioUnitManufacturer_Apple;
    const auto component = AudioComponentFindNext(nullptr, &description);
    if (!component) throw std::runtime_error("HAL output AudioUnit is unavailable");
    check(AudioComponentInstanceNew(component, &connection.unit), "AudioComponentInstanceNew");
    const UInt32 disabled = 0, enabled = 1;
    check(AudioUnitSetProperty(connection.unit, kAudioOutputUnitProperty_EnableIO,
        kAudioUnitScope_Input, 1, &disabled, sizeof(disabled)), "Disable audio input");
    check(AudioUnitSetProperty(connection.unit, kAudioOutputUnitProperty_EnableIO,
        kAudioUnitScope_Output, 0, &enabled, sizeof(enabled)), "Enable audio output");
    check(AudioUnitSetProperty(connection.unit, kAudioOutputUnitProperty_CurrentDevice,
        kAudioUnitScope_Global, 0, &device.id, sizeof(device.id)), "Select explicit audio output");

    AudioStreamBasicDescription requested{};
    requested.mSampleRate = device.rate;
    requested.mFormatID = kAudioFormatLinearPCM;
    requested.mFormatFlags = kAudioFormatFlagsNativeFloatPacked;
    requested.mFramesPerPacket = 1;
    requested.mChannelsPerFrame = 2;
    requested.mBitsPerChannel = 32;
    requested.mBytesPerFrame = 2 * sizeof(float);
    requested.mBytesPerPacket = requested.mBytesPerFrame;
    check(AudioUnitSetProperty(connection.unit, kAudioUnitProperty_StreamFormat,
        kAudioUnitScope_Input, 0, &requested, sizeof(requested)), "Set client stereo Float32 format");
    // Explicitly map the first two device channels; all other outputs are silent.
    std::vector<SInt32> map(device.channels, -1);
    map[0] = 0; map[1] = 1;
    check(AudioUnitSetProperty(connection.unit, kAudioOutputUnitProperty_ChannelMap,
        kAudioUnitScope_Output, 0, map.data(), static_cast<UInt32>(map.size() * sizeof(SInt32))), "Set output channel map");
    AURenderCallbackStruct callback{renderAudio, connection.context.get()};
    check(AudioUnitSetProperty(connection.unit, kAudioUnitProperty_SetRenderCallback,
        kAudioUnitScope_Input, 0, &callback, sizeof(callback)), "Set live render callback");
    check(AudioUnitInitialize(connection.unit), "AudioUnitInitialize");
    connection.audioInitialized = true;
    const auto actual = unitProperty<AudioStreamBasicDescription>(connection.unit, kAudioUnitProperty_StreamFormat,
        kAudioUnitScope_Input, 0, "Query client format");
    if (actual.mFormatID != requested.mFormatID || actual.mFormatFlags != requested.mFormatFlags ||
        actual.mSampleRate != requested.mSampleRate || actual.mChannelsPerFrame != 2 ||
        actual.mBitsPerChannel != 32 || actual.mFramesPerPacket != 1 ||
        actual.mBytesPerFrame != requested.mBytesPerFrame || actual.mBytesPerPacket != requested.mBytesPerPacket)
        throw std::runtime_error("AudioUnit did not retain the requested stereo Float32 client format/rate");
    const auto maximum = unitProperty<UInt32>(connection.unit, kAudioUnitProperty_MaximumFramesPerSlice,
        kAudioUnitScope_Global, 0, "Query maximum callback frames");
    if (maximum == 0 || maximum > maximumCallbackFrames || maximum < device.bufferFrames)
        throw std::runtime_error("Unsupported AudioUnit maximum callback frame count");
    connection.state->maxFrames = maximum;
    connection.state->sampleRate = actual.mSampleRate;
    mach_timebase_info_data_t timebase{};
    if (mach_timebase_info(&timebase) != KERN_SUCCESS || timebase.numer == 0 || timebase.denom == 0)
        throw std::runtime_error("Cannot query host clock timebase");
    connection.state->secondsPerHostTick = static_cast<double>(timebase.numer) / timebase.denom * 1e-9;
    return actual;
}

void prepareMidi(Connection& connection, int32_t uniqueId) {
    const auto client = hardware::processMidiClient();
    check(client.status, "MIDIClientCreate");
    size_t matches = 0;
    for (ItemCount i = 0, count = MIDIGetNumberOfSources(); i < count; ++i) {
        const auto source = MIDIGetSource(i);
        SInt32 candidate = 0;
        if (source && MIDIObjectGetIntegerProperty(source, kMIDIPropertyUniqueID, &candidate) == noErr && candidate == uniqueId) {
            connection.source = source;
            ++matches;
        }
    }
    if (matches != 1) throw std::runtime_error(matches == 0 ? "MIDI source ID not found" : "MIDI source ID is ambiguous");
    if (!sourcePresent(connection.source, uniqueId)) throw std::runtime_error("Selected MIDI source is unavailable");
    const auto state = connection.state;
    check(MIDIInputPortCreateWithBlock(client.client, CFSTR("MAM live notes"), &connection.port,
        ^(const MIDIPacketList* packets, void*) { receiveMidi(state, packets); }), "MIDIInputPortCreateWithBlock");
    check(MIDIPortConnectSource(connection.port, connection.source, nullptr), "MIDIPortConnectSource");
    connection.midiConnected = true;
}

void verifySelection(const Connection& connection, const DeviceSnapshot& original, int32_t sourceId) {
    if (!sourcePresent(connection.source, sourceId)) throw std::runtime_error("Selected MIDI source disappeared or changed");
    const auto current = inspectDevice(original.id);
    if (current.uid != original.uid || current.rate != original.rate || current.bufferFrames != original.bufferFrames ||
        current.channels != original.channels)
        throw std::runtime_error("Selected audio device identity/rate/buffer/layout changed");
    if (unitProperty<AudioDeviceID>(connection.unit, kAudioOutputUnitProperty_CurrentDevice,
        kAudioUnitScope_Global, 0, "Query selected AudioUnit device") != original.id)
        throw std::runtime_error("AudioUnit changed the selected device");
}

Json statsJson(const LiveMidiStats& stats) {
    return {{"callbacks", stats.callbacks}, {"rendered_frames", stats.renderedFrames},
        {"messages", stats.messages}, {"ignored_messages", stats.ignoredMessages},
        {"notes_started", stats.notesStarted}, {"duplicate_note_ons", stats.duplicateNoteOns},
        {"note_offs", stats.noteOffs}, {"unmatched_note_offs", stats.unmatchedNoteOffs},
        {"held_keys", stats.heldKeys}, {"sustained_keys", stats.sustainedKeys},
        {"active_note", stats.activeNote}, {"sustain", stats.sustain},
        {"amplitude_active", stats.amplitudeActive}, {"instrument_id", static_cast<int>(stats.instrument)},
        {"active_voices", stats.activeVoices}, {"stolen_voices", stats.stolenVoices},
        {"panics", stats.panics}, {"faults", stats.faults},
        {"dropped_messages", stats.droppedMessages}, {"dropped_input_chunks", stats.droppedInputChunks},
        {"stream_discontinuities", stats.streamDiscontinuities}, {"malformed_bytes", stats.malformedBytes},
        {"interrupted_messages", stats.interruptedMessages}, {"peak", stats.peak}, {"stopped", stats.stopped},
        {"meter_left", stats.meterLeft}, {"meter_right", stats.meterRight},
        {"panic_discarded_messages", stats.panicDiscardedMessages}};
}
// At most one native session owns devices in this process. A failed teardown
// is a process-wide latch: constructing a new controller cannot retry around it.
std::atomic<bool> nativeSessionActive{false};
std::atomic<bool> nativeSessionQuarantined{false};

class NativeLiveSessionBackend final : public LiveSessionBackend {
public:
    ~NativeLiveSessionBackend() override { close(); }

    LiveSessionDeviceInfo prepare(const LiveMidiOptions& options) override {
        if (nativeSessionQuarantined.load())
            throw std::runtime_error("Native audio cleanup previously failed; quit before restarting");
        bool expected = false;
        if (!nativeSessionActive.compare_exchange_strong(expected, true))
            throw std::runtime_error("A native live session is already active");
        lease_ = true;
        // Recheck after admission in case the preceding owner quarantined while
        // this worker was competing for its lease.
        if (nativeSessionQuarantined.load())
            throw std::runtime_error("Native audio cleanup previously failed; quit before restarting");
        options_ = options;
        device_ = inspectDevice(options.outputDeviceId);
        if (!options.outputDeviceUid.empty() && options.outputDeviceUid != device_.uid)
            throw std::runtime_error("Selected audio device UID no longer matches its ID");
        const auto format = prepareAudio(connection_, device_);
        if (options.captureOutput) connection_.state->history = std::make_shared<AudioHistory>(format.mSampleRate);
        connection_.state->renderer = std::make_unique<LiveMidiRenderer>(format.mSampleRate,
            connection_.state->maxFrames, options.channel, options.gainDb, options.controls, options.instrument,
            connection_.state->history.get());
        prepareMidi(connection_, options.sourceUniqueId);
        verifySelection();
        return {device_.name, device_.uid, sourceName(connection_.source), format.mSampleRate,
                device_.bufferFrames, device_.channels, connection_.state->maxFrames};
    }

    void activate() override {
        verifySelection();
        connection_.state->acceptingMidi.store(true);
        connection_.state->audioEnabled.store(true);
        connection_.audioStartAttempted = true;
        check(AudioOutputUnitStart(connection_.unit), "AudioOutputUnitStart");
    }

    void verifySelection() override {
        mam::live::verifySelection(connection_, device_, options_.sourceUniqueId);
    }

    LiveSessionMetrics metrics() const override {
        const auto& state = *connection_.state;
        LiveSessionMetrics result;
        result.rendererAvailable = static_cast<bool>(state.renderer);
        if (state.renderer) result.renderer = state.renderer->stats();
        result.completedAudioCallbacks = state.completedAudioCallbacks.load();
        result.callbackComputeBudgetExceeded = state.overBudgetCallbacks.load();
        result.maximumCallbackComputeSeconds = static_cast<double>(state.maximumCallbackTicks.load()) * state.secondsPerHostTick;
        result.platformFaults = state.platformFaults.load();
        return result;
    }

    bool setParameter(LiveParameter parameter, float value) override {
        return connection_.state->renderer && connection_.state->renderer->setParameter(parameter, value);
    }

    bool setParameterTracked(LiveParameter parameter, float value, uint32_t revision) override {
        return connection_.state->renderer && connection_.state->renderer->setParameter(parameter, value, revision);
    }

    std::shared_ptr<const AudioHistory> audioHistory() const override {
        return connection_.state->history;
    }

    void panic() override {
        if (connection_.state->renderer) connection_.state->renderer->requestPanic();
    }

    LiveSessionCleanup close() noexcept override {
        auto cleanup = connection_.close();
        if (lease_) {
            if (!cleanup.complete()) nativeSessionQuarantined.store(true);
            nativeSessionActive.store(false);
            lease_ = false;
        }
        if (nativeSessionQuarantined.load() && cleanup.complete())
            cleanup.issues[cleanup.issueCount++] = {"NativeSessionQuarantined", -1};
        return cleanup;
    }

private:
    Connection connection_;
    LiveMidiOptions options_;
    DeviceSnapshot device_;
    bool lease_ = false;
};

Json startupJson(const LiveMidiOptions& options, const LiveSessionDeviceInfo& device) {
    return {{"event", "live_started"}, {"instrument", options.instrument == LiveInstrument::Acid
        ? "MAM live acid (TB303 legacy core with explicit outer gate)" : "MAM live Poly (8 keyboard voices)"},
        {"source_unique_id", options.sourceUniqueId}, {"source_name", device.sourceName},
        {"output_device_id", options.outputDeviceId}, {"output_device_name", device.outputName},
        {"channel", options.channel}, {"gain_db", options.gainDb}, {"requested_seconds", options.seconds},
        {"control_map", {{"cutoff_cc", options.controls.cutoff},
                         {"resonance_cc", options.controls.resonance},
                         {"env_mod_cc", options.controls.envMod}}},
        {"hardware_nominal_sample_rate_hz", device.sampleRate}, {"hardware_buffer_frames", device.bufferFrames},
        {"hardware_output_channels", device.outputChannels}, {"selected_output_channels", {1, 2}},
        {"client_sample_rate_hz", device.sampleRate}, {"client_format", "Float32 interleaved stereo"},
        {"maximum_callback_frames", device.maximumCallbackFrames}, {"callback_stall_timeout_seconds", 1.0},
        {"input_timing", "received order at callback boundaries; at most 256 messages per callback; host timestamps are not scheduled"},
        {"callback_budget_metric", "callback compute time versus frames/client rate; not driver underruns or measured latency"},
        {"hardware_settings_changed", false}, {"midi_output", false}};
}
} // namespace

std::unique_ptr<LiveSessionBackend> makeNativeLiveSessionBackend() {
    return std::make_unique<NativeLiveSessionBackend>();
}

int runLiveMidi(const LiveMidiOptions& options, std::ostream& output, std::ostream& diagnostics) {
    try {
        validate(options);
        InterruptScope interruptScope;
        // Preserve the existing preactivation startup record. No pipe writes
        // occur while the service is running; only typed snapshots are polled.
        LiveSessionController controller(makeNativeLiveSessionBackend,
            [&](const LiveSessionDeviceInfo& device) { emit(output, startupJson(options, device)); });
        if (!controller.start(options)) {
            diagnostics << "Live MIDI: " << controller.snapshot().error << '\n';
            return 1;
        }
        LiveSessionSnapshot result;
        while (true) {
            if (interrupted.load(std::memory_order_relaxed)) controller.requestStop();
            result = controller.snapshot();
            if (result.state == LiveSessionState::Stopped || result.state == LiveSessionState::Failed) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        if (!result.error.empty()) diagnostics << "Live MIDI failed: " << result.error << '\n';
        Json failures = Json::array();
        const bool failed = result.state == LiveSessionState::Failed;
        if (failed) failures.push_back({{"reason", result.reason}, {"detail", result.error}});
        Json cleanupErrors = Json::array();
        for (uint32_t i = 0; i < result.cleanup.issueCount; ++i) {
            const auto& issue = result.cleanup.issues[i];
            cleanupErrors.push_back({{"operation", issue.operation}, {"os_status", issue.status}});
        }
        const bool hadRenderer = result.metrics.rendererAvailable;
        emit(output, {{"event", "live_finished"}, {"status", failed ? "incomplete" : "completed"},
            {"reason", interrupted.load(std::memory_order_relaxed) && result.reason == "stopped" ? "interrupted" : result.reason},
            {"audio_started", result.audioStarted}, {"source_unique_id", options.sourceUniqueId},
            {"output_device_id", options.outputDeviceId}, {"elapsed_seconds", result.elapsedSeconds},
            {"failure_reasons", failures}, {"renderer", hadRenderer ? statsJson(result.stats) : Json(nullptr)},
            {"renderer_before_shutdown", hadRenderer ? statsJson(result.beforeShutdown) : Json(nullptr)},
            {"completed_audio_callbacks", result.metrics.completedAudioCallbacks},
            {"callback_compute_budget_exceeded", result.metrics.callbackComputeBudgetExceeded},
            {"maximum_callback_compute_seconds", result.metrics.maximumCallbackComputeSeconds},
            {"platform_faults", result.metrics.platformFaults},
            {"audio_callbacks_quiescent", result.cleanup.audioQuiescent},
            {"midi_callbacks_quiescent", result.cleanup.midiQuiescent},
            {"callback_context_retained_until_process_exit", result.cleanup.contextRetained},
            {"shutdown_errors", cleanupErrors}, {"restart_allowed", result.restartAllowed},
            {"latency_measured", false}, {"audible_playback_accepted", false}});
        return failed ? 1 : 0;
    } catch (const std::exception& error) {
        diagnostics << "Live MIDI: " << error.what() << '\n';
        return 1;
    }
}
} // namespace mam::live
