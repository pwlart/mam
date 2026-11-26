#include "MidiDevices.hpp"
#include "MidiInbox.hpp"
#include "MidiReport.hpp"

#include <CoreFoundation/CoreFoundation.h>
#include <CoreMIDI/CoreMIDI.h>
#include <mach/mach_time.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <memory>
#include <ostream>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace mam::hardware {
namespace {
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;

void addError(Json& errors, MIDIObjectRef object, const char* operation, OSStatus status) {
    errors.push_back({{"object_ref", object}, {"operation", operation}, {"os_status", status}});
}

struct CFStringOwner {
    CFStringRef value = nullptr;
    ~CFStringOwner() { if (value) CFRelease(value); }
    CFStringOwner() = default;
    CFStringOwner(const CFStringOwner&) = delete;
    CFStringOwner& operator=(const CFStringOwner&) = delete;
};

Json stringProperty(MIDIObjectRef object, CFStringRef key, const char* label, Json& errors) {
    CFStringOwner text;
    const auto error = MIDIObjectGetStringProperty(object, key, &text.value);
    if (error != noErr) { addError(errors, object, label, error); return nullptr; }
    if (!text.value || CFGetTypeID(text.value) != CFStringGetTypeID()) {
        errors.push_back({{"object_ref", object}, {"operation", label}, {"reason", "invalid string property"}});
        return nullptr;
    }
    const auto capacity = CFStringGetMaximumSizeForEncoding(CFStringGetLength(text.value), kCFStringEncodingUTF8);
    if (capacity < 0 || capacity > 1024 * 1024) {
        errors.push_back({{"object_ref", object}, {"operation", label}, {"reason", "string property exceeds diagnostic limit"}});
        return nullptr;
    }
    std::vector<char> bytes(static_cast<size_t>(capacity) + 1);
    if (!CFStringGetCString(text.value, bytes.data(), static_cast<CFIndex>(bytes.size()), kCFStringEncodingUTF8)) {
        errors.push_back({{"object_ref", object}, {"operation", label}, {"reason", "UTF-8 conversion failed"}});
        return nullptr;
    }
    return std::string(bytes.data());
}

Json integerProperty(MIDIObjectRef object, CFStringRef key, const char* label, Json& errors) {
    SInt32 value = 0;
    const auto error = MIDIObjectGetIntegerProperty(object, key, &value);
    if (error != noErr) { addError(errors, object, label, error); return nullptr; }
    return value;
}

Json endpointDescription(MIDIEndpointRef endpoint, Json& errors) {
    Json result = {{"endpoint_ref", endpoint}};
    result["unique_id"] = integerProperty(endpoint, kMIDIPropertyUniqueID, "unique_id", errors);
    result["name"] = stringProperty(endpoint, kMIDIPropertyName, "name", errors);
    result["display_name"] = stringProperty(endpoint, kMIDIPropertyDisplayName, "display_name", errors);
    result["manufacturer"] = stringProperty(endpoint, kMIDIPropertyManufacturer, "manufacturer", errors);
    result["model"] = stringProperty(endpoint, kMIDIPropertyModel, "model", errors);
    const auto offline = integerProperty(endpoint, kMIDIPropertyOffline, "offline", errors);
    result["offline"] = offline.is_null() ? Json(nullptr) : Json(offline.get<int32_t>() != 0);
    return result;
}

// A CLI command creates one client and disposes it on exit. CoreMIDI discourages
// repeated last-client disposal/recreation within the same long-lived process.
struct Client {
    MIDIClientRef value = 0;
    ~Client() { if (value) MIDIClientDispose(value); }
    Client() = default;
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;
};

struct MonitorState {
    MidiInbox inbox;
    std::atomic<bool> accepting{false};
    std::atomic<uint32_t> activeCallbacks{0};
};

void receivePackets(const std::shared_ptr<MonitorState>& state,
                    const MIDIPacketList* packets) noexcept {
    // Increment before testing the gate: after closing it, observing zero active
    // callbacks proves all callbacks that could mutate the inbox have finished.
    state->activeCallbacks.fetch_add(1);
    if (state->accepting.load() && packets) {
        const MIDIPacket* packet = &packets->packet[0];
        for (UInt32 index = 0; index < packets->numPackets; ++index) {
            state->inbox.receive(std::span<const uint8_t>(packet->data, packet->length), packet->timeStamp);
            packet = MIDIPacketNext(packet);
        }
    }
    state->activeCallbacks.fetch_sub(1);
}

struct Connection {
    std::shared_ptr<MonitorState> state = std::make_shared<MonitorState>();
    MIDIClientRef client = 0;
    MIDIPortRef port = 0;
    MIDIEndpointRef source = 0;
    bool connected = false;
    Connection() = default;
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;
    ~Connection() { close(nullptr); }

    void close(Json* errors) noexcept {
        state->accepting.store(false);
        auto remember = [&](const char* operation, OSStatus error) {
            if (errors && error != noErr) {
                try { addError(*errors, source, operation, error); } catch (...) {}
            }
        };
        if (connected) {
            remember("MIDIPortDisconnectSource", MIDIPortDisconnectSource(port, source));
            connected = false;
        }
        if (port) { remember("MIDIPortDispose", MIDIPortDispose(port)); port = 0; }
        if (client) { remember("MIDIClientDispose", MIDIClientDispose(client)); client = 0; }
    }
};

volatile std::sig_atomic_t interrupted = 0;
void interruptMonitor(int) { interrupted = 1; }

struct InterruptScope {
    using Handler = void (*)(int);
    Handler previous = SIG_ERR;
    InterruptScope() {
        interrupted = 0;
        previous = std::signal(SIGINT, interruptMonitor);
        if (previous == SIG_ERR) throw std::runtime_error("Cannot install MIDI monitor interrupt handler");
    }
    ~InterruptScope() { if (previous != SIG_ERR) std::signal(SIGINT, previous); }
};


bool sourcePresent(MIDIEndpointRef source, int32_t uniqueId) {
    SInt32 actualId = 0;
    if (MIDIObjectGetIntegerProperty(source, kMIDIPropertyUniqueID, &actualId) != noErr || actualId != uniqueId) return false;
    SInt32 offline = 0;
    const auto error = MIDIObjectGetIntegerProperty(source, kMIDIPropertyOffline, &offline);
    if (error != noErr && error != kMIDIUnknownProperty) return false;
    if (error == noErr && offline != 0) return false;
    const auto count = MIDIGetNumberOfSources();
    for (ItemCount index = 0; index < count; ++index)
        if (MIDIGetSource(index) == source) return true;
    return false;
}

void writeRecord(std::ostream& output, Json record) {
    record["schema_version"] = 1;
    output << record.dump() << '\n';
    output.flush();
    if (!output) throw std::runtime_error("MIDI monitor output failed");
}
} // namespace

Json discoverMidiDevices() {
    Json result = {{"status", "ok"}, {"sources", Json::array()}, {"destinations", Json::array()},
                   {"errors", Json::array()}};
    auto& errors = result["errors"];
    Client client;
    const auto error = MIDIClientCreate(CFSTR("MAM read-only MIDI discovery"), nullptr, nullptr, &client.value);
    if (error != noErr) {
        addError(errors, 0, "MIDIClientCreate", error);
        result["status"] = "error";
        return result;
    }
    const auto append = [&](const char* key, ItemCount count, auto getEndpoint) {
        for (ItemCount index = 0; index < count; ++index) {
            const auto endpoint = getEndpoint(index);
            if (!endpoint) {
                errors.push_back({{"operation", key}, {"index", index}, {"reason", "endpoint disappeared during enumeration"}});
                continue;
            }
            result[key].push_back(endpointDescription(endpoint, errors));
        }
    };
    append("sources", MIDIGetNumberOfSources(), MIDIGetSource);
    append("destinations", MIDIGetNumberOfDestinations(), MIDIGetDestination);
    if (!errors.empty()) result["status"] = "partial";
    return result;
}

int monitorMidi(int32_t sourceUniqueId, double seconds,
                std::ostream& output, std::ostream& diagnostics) {
    if (sourceUniqueId == 0 || !std::isfinite(seconds) || seconds < 1.0 || seconds > 300.0) {
        diagnostics << "MIDI monitor requires a nonzero source unique ID and 1..300 seconds\n";
        return 1;
    }
    try {
        Connection connection;
        auto error = MIDIClientCreate(CFSTR("MAM read-only MIDI monitor"), nullptr, nullptr, &connection.client);
        if (error != noErr) throw std::runtime_error("MIDIClientCreate failed: " + std::to_string(error));
        size_t matches = 0;
        const auto count = MIDIGetNumberOfSources();
        for (ItemCount index = 0; index < count; ++index) {
            const auto source = MIDIGetSource(index);
            SInt32 uniqueId = 0;
            if (source && MIDIObjectGetIntegerProperty(source, kMIDIPropertyUniqueID, &uniqueId) == noErr && uniqueId == sourceUniqueId) {
                connection.source = source;
                ++matches;
            }
        }
        if (matches != 1) throw std::runtime_error(matches == 0 ? "MIDI source ID not found" : "MIDI source ID is ambiguous");
        if (!sourcePresent(connection.source, sourceUniqueId)) throw std::runtime_error("MIDI source is offline or unavailable");
        Json propertyErrors = Json::array();
        const auto source = endpointDescription(connection.source, propertyErrors);

        // CoreMIDI retains/copies the receive block. Its shared ownership keeps
        // callback state alive even if a callback overlaps disconnect/disposal.
        // This MIDI 1 byte-stream API avoids claiming MIDI 2/UMP interpretation.
        const auto state = connection.state;
        error = MIDIInputPortCreateWithBlock(connection.client, CFSTR("MAM input monitor"), &connection.port,
            ^(const MIDIPacketList* packets, void*) { receivePackets(state, packets); });
        if (error != noErr) throw std::runtime_error("MIDIInputPortCreateWithBlock failed: " + std::to_string(error));
        InterruptScope signalScope;
        const auto start = Clock::now();
        const auto deadline = start + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(seconds));
        const auto startHostTime = mach_absolute_time();
        mach_timebase_info_data_t timebase{};
        const auto timebaseStatus = mach_timebase_info(&timebase);
        connection.state->accepting.store(true);
        error = MIDIPortConnectSource(connection.port, connection.source, nullptr);
        if (error != noErr) throw std::runtime_error("MIDIPortConnectSource failed: " + std::to_string(error));
        connection.connected = true;
        Json beginning = {{"event", "monitor_started"}, {"source_unique_id", sourceUniqueId},
            {"source", source}, {"property_errors", propertyErrors}, {"requested_seconds", seconds},
            {"start_host_time_ticks", startHostTime}, {"timestamp_origin", "CoreMIDI packet host ticks; zero is preserved"},
            {"observation_clock", "steady clock on the reporting thread; not keypress or reception latency"},
            {"sysex_policy", "payload skipped; bytes counted"}};
        if (timebaseStatus == KERN_SUCCESS)
            beginning["host_timebase"] = {{"numer", timebase.numer}, {"denom", timebase.denom}};
        else beginning["host_timebase"] = nullptr;
        writeRecord(output, std::move(beginning));

        uint64_t observed = 0;
        auto emit = [&](const MidiMessage& message) {
            auto record = describeMidiMessage(message);
            record["event"] = "midi_message";
            record["source_unique_id"] = sourceUniqueId;
            record["sequence"] = ++observed;
            record["reported_after_start_seconds"] = std::chrono::duration<double>(Clock::now() - start).count();
            writeRecord(output, std::move(record));
        };
        std::string reason = "duration_elapsed";
        bool failed = false;
        auto nextSourceCheck = start;
        while (Clock::now() < deadline && !interrupted) {
            MidiMessage message;
            // A busy source cannot keep a drain loop running past the deadline.
            for (size_t batch = 0; batch < 256 && Clock::now() < deadline && !interrupted; ++batch) {
                if (!state->inbox.pop(message)) break;
                emit(message);
            }
            const auto now = Clock::now();
            if (now >= nextSourceCheck) {
                if (!sourcePresent(connection.source, sourceUniqueId)) {
                    reason = "source_unavailable"; failed = true; break;
                }
                nextSourceCheck = now + std::chrono::milliseconds(250);
            }
            if (now < deadline && !interrupted)
                std::this_thread::sleep_until(std::min(deadline, now + std::chrono::milliseconds(2)));
        }
        const bool sourceUnavailable = reason == "source_unavailable";
        if (interrupted && !failed) reason = "interrupted";
        Json shutdownErrors = Json::array();
        connection.close(&shutdownErrors);
        const auto quiescenceDeadline = Clock::now() + std::chrono::seconds(1);
        while (state->activeCallbacks.load() != 0 && Clock::now() < quiescenceDeadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        const bool quiescent = state->activeCallbacks.load() == 0;
        if (quiescent) {
            MidiMessage message;
            for (size_t remaining = 0; remaining < MidiInbox::capacity() && state->inbox.pop(message); ++remaining) emit(message);
        } else {
            reason = "callback_shutdown_incomplete"; failed = true;
        }
        if (!shutdownErrors.empty()) failed = true;
        const auto droppedMessages = state->inbox.droppedMessages();
        const auto droppedChunks = state->inbox.droppedInputChunks();
        const auto discontinuities = state->inbox.streamDiscontinuities();
        if (droppedMessages != 0 || droppedChunks != 0 || discontinuities != 0) failed = true;
        Json failureReasons = Json::array();
        if (sourceUnavailable) failureReasons.push_back("source_unavailable");
        if (!quiescent) failureReasons.push_back("callback_shutdown_incomplete");
        if (!shutdownErrors.empty()) failureReasons.push_back("shutdown_error");
        if (droppedMessages != 0 || droppedChunks != 0) failureReasons.push_back("input_data_loss");
        if (discontinuities != 0) failureReasons.push_back("input_stream_discontinuity");
        writeRecord(output, {{"event", "monitor_finished"}, {"source_unique_id", sourceUniqueId},
            {"status", failed ? "incomplete" : "completed"}, {"reason", reason},
            {"failure_reasons", failureReasons},
            {"observed_messages", observed}, {"dropped_messages", droppedMessages},
            {"dropped_input_chunks", droppedChunks}, {"ignored_sysex_bytes", state->inbox.ignoredSysExBytes()},
            {"stream_discontinuities", discontinuities},
            {"malformed_bytes", state->inbox.malformedBytes()}, {"interrupted_messages", state->inbox.interruptedMessages()},
            {"callback_quiescent", quiescent}, {"shutdown_errors", shutdownErrors},
            {"elapsed_seconds", std::chrono::duration<double>(Clock::now() - start).count()},
            {"hardware_validation", "not established by capture or an empty event list"}});
        return failed ? 1 : 0;
    } catch (const std::exception& error) {
        diagnostics << "MIDI monitor failed: " << error.what() << '\n';
        return 1;
    }
}
} // namespace mam::hardware
