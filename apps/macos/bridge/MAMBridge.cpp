#include "MAMBridge.h"

#include "hardware/AudioDevices.hpp"
#include "hardware/MidiDevices.hpp"
#include "live/LiveSessionController.hpp"
#include <cstdlib>
#include <cstring>
#include <exception>
#include <string>

using namespace mam::live;
using Json = nlohmann::json;

struct MamConsole {
    LiveSessionController session;
    std::string bridgeError;
};

namespace {
char* copyJson(const Json& value) {
    const auto text = value.dump();
    auto* result = static_cast<char*>(std::malloc(text.size() + 1));
    if (result) std::memcpy(result, text.c_str(), text.size() + 1);
    return result;
}

const char* stateName(LiveSessionState state) noexcept {
    switch (state) {
    case LiveSessionState::Idle: return "idle";
    case LiveSessionState::Preparing: return "preparing";
    case LiveSessionState::Running: return "running";
    case LiveSessionState::Stopping: return "stopping";
    case LiveSessionState::Stopped: return "stopped";
    case LiveSessionState::Failed: return "failed";
    }
    return "failed";
}

void rememberException(MamConsole* console) noexcept {
    if (!console) return;
    try {
        try { throw; }
        catch (const std::exception& error) { console->bridgeError = error.what(); }
        catch (...) { console->bridgeError = "Unexpected engine boundary failure"; }
    } catch (...) { /* Allocation failure is reported by a null snapshot. */ }
}
}

extern "C" {
MamConsole* mam_console_create(void) {
    try { return new MamConsole; } catch (...) { return nullptr; }
}

void mam_console_destroy(MamConsole* console) {
    // The controller joins its worker; the app calls this on its native queue.
    delete console;
}

void mam_console_free_string(char* text) { std::free(text); }

char* mam_console_inventory_json(void) {
    try {
        auto audio = mam::hardware::discoverAudioDevices();
        auto midi = mam::hardware::discoverMidiDevices();
        const bool complete = audio.value("status", "") == "ok" && midi.value("status", "") == "ok";
        return copyJson({{"schema_version", 1}, {"status", complete ? "ok" : "partial"},
                         {"audio", std::move(audio)}, {"midi", std::move(midi)}});
    } catch (...) { return nullptr; }
}

char* mam_console_parameters_json(void) {
    try {
        Json parameters = Json::array();
        for (const auto& parameter : liveParameters)
            parameters.push_back({{"id", static_cast<int>(parameter.id)}, {"name", parameter.name},
                {"unit", parameter.unit}, {"minimum", parameter.minimum}, {"maximum", parameter.maximum},
                {"default_value", parameter.defaultValue}, {"logarithmic", parameter.logarithmic}});
        return copyJson({{"schema_version", 1}, {"parameters", std::move(parameters)}});
    } catch (...) { return nullptr; }
}

char* mam_console_snapshot_json(MamConsole* console) {
    if (!console) return nullptr;
    try {
        const auto snapshot = console->session.snapshot();
        const auto& stats = snapshot.stats;
        return copyJson({{"schema_version", 1}, {"state", stateName(snapshot.state)},
            {"error", console->bridgeError.empty() ? snapshot.error : console->bridgeError},
            {"reason", snapshot.reason}, {"restart_allowed", snapshot.restartAllowed},
            {"audio_started", snapshot.audioStarted}, {"cleanup_complete", snapshot.cleanupComplete},
            {"sample_rate_hz", snapshot.sampleRate}, {"buffer_frames", snapshot.bufferFrames},
            {"elapsed_seconds", snapshot.elapsedSeconds},
            {"renderer", {{"active_note", stats.activeNote}, {"held_keys", stats.heldKeys},
                {"sustained_keys", stats.sustainedKeys}, {"sustain", stats.sustain},
                {"amplitude_active", stats.amplitudeActive}, {"messages", stats.messages},
                {"notes_started", stats.notesStarted}, {"meter_left", stats.meterLeft},
                {"meter_right", stats.meterRight}, {"peak", stats.peak}, {"faults", stats.faults},
                {"dropped_messages", stats.droppedMessages}, {"dropped_input_chunks", stats.droppedInputChunks},
                {"cutoff_hz", stats.cutoffHz}, {"resonance", stats.resonance},
                {"envelope_mod", stats.envelopeMod}, {"gain_db", stats.gainDb}}}});
    } catch (...) { return nullptr; }
}

int mam_console_start(MamConsole* console, uint32_t output_id, int32_t source_id,
                      uint8_t channel, float gain_db, uint8_t cutoff_cc,
                      uint8_t resonance_cc, uint8_t env_mod_cc, const char* output_uid,
                      float cutoff_hz, float resonance, float envelope_mod) {
    if (!console || !output_uid || *output_uid == '\0') return 0;
    try {
        console->bridgeError.clear();
        LiveMidiOptions options;
        options.outputDeviceId = output_id;
        options.outputDeviceUid = output_uid;
        options.sourceUniqueId = source_id;
        options.channel = channel;
        options.gainDb = gain_db;
        options.seconds = 0;
        options.controls = {cutoff_cc, resonance_cc, env_mod_cc};
        options.initialParameters = std::array<float, 3>{cutoff_hz, resonance, envelope_mod};
        return console->session.start(options) ? 1 : 0;
    } catch (...) { rememberException(console); return 0; }
}

void mam_console_stop(MamConsole* console) {
    if (!console) return;
    try { console->session.requestStop(); } catch (...) { rememberException(console); }
}

void mam_console_panic(MamConsole* console) {
    if (!console) return;
    try { console->session.requestPanic(); } catch (...) { rememberException(console); }
}

int mam_console_set_parameter(MamConsole* console, int parameter, float value) {
    if (!console || parameter < 0 || parameter >= static_cast<int>(liveParameters.size())) return 0;
    try {
        return console->session.setParameter(static_cast<LiveParameter>(parameter), value) ? 1 : 0;
    } catch (...) { rememberException(console); return 0; }
}
}
