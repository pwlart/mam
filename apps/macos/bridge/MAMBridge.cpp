#include "MAMBridge.h"

#include "hardware/AudioDevices.hpp"
#include "hardware/MidiDevices.hpp"
#include "live/LiveSessionController.hpp"
#include "live/LiveCaptureExport.hpp"
#include "tools/CoreBuildInfo.hpp"
#include <algorithm>
#include <array>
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

struct MamCapture {
    AudioHistorySnapshot audio;
    Json context;
    std::string error;
};

namespace {
char* copyJson(const Json& value) {
    const auto text = value.dump();
    auto* result = static_cast<char*>(std::malloc(text.size() + 1));
    if (result) std::memcpy(result, text.c_str(), text.size() + 1);
    return result;
}

// Called on the console control queue after the block snapshot has been copied.
Json controllerJson(const ControllerObservation& frame) {
    Json keys = Json::array(), voices = Json::array(), cc = Json::array(), events = Json::array();
    for (size_t note = 0; note < frame.keys.size(); ++note) {
        const auto& key = frame.keys[note];
        if (key.velocity != 0)
            keys.push_back({{"note", note}, {"velocity", key.velocity}, {"sustained", key.sustained}});
    }
    for (const auto& voice : frame.voices)
        if (voice.note >= 0) voices.push_back({{"note", voice.note}, {"releasing", voice.releasing}});
    for (auto value : frame.cc)
        cc.push_back(value == ControllerObservation::unknownCC ? Json(nullptr) : Json(value));
    const auto retained = std::min<uint64_t>(frame.eventCount, frame.recent.size());
    const auto evicted = frame.eventCount - retained;
    for (uint64_t offset = 0; offset < retained; ++offset) {
        const auto& event = frame.recent[(evicted + offset) % frame.recent.size()];
        events.push_back({{"status", event.status}, {"data1", event.data1}, {"data2", event.data2}});
    }
    return {{"keys", std::move(keys)}, {"voices", std::move(voices)}, {"cc", std::move(cc)},
            {"bend", frame.bend < 0 ? Json(nullptr) : Json(frame.bend)},
            {"events", std::move(events)}, {"evicted", evicted}};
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

char* mam_console_visualization_json(MamConsole* console) {
    try {
        if (!console) throw std::invalid_argument("No live session controller");
        const auto view = console->session.visualization();
        Json left = Json::array(), right = Json::array(), bands = Json::array();
        if (view.available) {
            for (const auto& point : view.waveformLeft)
                left.push_back({{"min", point.minimum}, {"max", point.maximum}});
            for (const auto& point : view.waveformRight)
                right.push_back({{"min", point.minimum}, {"max", point.maximum}});
            for (const auto& band : view.bands)
                bands.push_back({{"low_hz", band.lowHz}, {"high_hz", band.highHz},
                    {"dbfs", band.dbfs}, {"supported", band.supported}});
        }
        return copyJson({{"schema_version", 1}, {"available", view.available},
            {"sample_rate", view.sampleRate}, {"end_frame", view.endFrame},
            {"window_frames", view.windowFrames}, {"waveform_seconds", view.waveformSeconds},
            {"waveform_left", std::move(left)}, {"waveform_right", std::move(right)},
            {"bands", std::move(bands)}, {"fft_size", view.fftSize}, {"resolution_hz", view.resolutionHz}});
    } catch (const std::exception& error) {
        try { return copyJson({{"status", "error"}, {"error", error.what()}}); } catch (...) { return nullptr; }
    } catch (...) { return nullptr; }
}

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
        constexpr std::array instruments{LiveInstrument::Acid, LiveInstrument::Poly};
        constexpr std::array waveformNames{"Saw", "Square", "Triangle", "Sine"};
        for (const auto& parameter : liveParameters) {
            Json supported = Json::array();
            for (const auto instrument : instruments)
                if (parameterSupported(instrument, parameter.id)) supported.push_back(static_cast<int>(instrument));
            Json choices = Json::array();
            if (parameter.id == LiveParameter::Waveform) {
                for (size_t value = 0; value < waveformNames.size(); ++value) {
                    Json allowed = Json::array();
                    for (const auto instrument : instruments)
                        if (validLiveParameter(instrument, parameter.id, static_cast<float>(value)))
                            allowed.push_back(static_cast<int>(instrument));
                    choices.push_back({{"value", value}, {"name", waveformNames[value]}, {"instruments", std::move(allowed)}});
                }
            }
            parameters.push_back({{"id", static_cast<int>(parameter.id)}, {"name", parameter.name},
                {"unit", parameter.unit}, {"minimum", parameter.minimum}, {"maximum", parameter.maximum},
                {"default_value", parameter.defaultValue}, {"logarithmic", parameter.logarithmic},
                {"instruments", std::move(supported)}, {"choices", std::move(choices)}});
        }
        return copyJson({{"schema_version", 2}, {"parameters", std::move(parameters)},
            {"core_build", Json::parse(mamCoreBuildInfoJson())},
            {"instruments", {{{"id", 0}, {"name", "Acid"}, {"voices", 1}},
                             {{"id", 1}, {"name", "Poly"}, {"voices", 8}}}}});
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
            {"capture", {{"frames", snapshot.captureFrames}, {"total_frames", snapshot.captureTotalFrames},
                {"sample_rate", snapshot.captureSampleRate}, {"dropped_frames", snapshot.captureDroppedFrames},
                {"faulted", snapshot.captureFaulted}}},
            {"renderer", {{"controller", controllerJson(stats.controller)}, {"active_note", stats.activeNote}, {"held_keys", stats.heldKeys},
                {"instrument", static_cast<int>(stats.instrument)}, {"active_voices", stats.activeVoices},
                {"stolen_voices", stats.stolenVoices}, {"parameter_values", stats.parameterValues},
                {"gui_parameter_values", stats.guiParameterValues},
                {"parameter_revisions", stats.parameterRevisions},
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
    std::array<float, liveParameterCount> values{};
    for (const auto& parameter : liveParameters) values[static_cast<size_t>(parameter.id)] = parameter.defaultValue;
    values[static_cast<size_t>(LiveParameter::CutoffHz)] = cutoff_hz;
    values[static_cast<size_t>(LiveParameter::Resonance)] = resonance;
    values[static_cast<size_t>(LiveParameter::EnvelopeMod)] = envelope_mod;
    values[static_cast<size_t>(LiveParameter::GainDb)] = gain_db;
    return mam_console_start_instrument(console, output_id, source_id, channel, cutoff_cc,
        resonance_cc, env_mod_cc, output_uid, static_cast<int>(LiveInstrument::Acid),
        values.data(), static_cast<uint32_t>(values.size()));
}

int mam_console_start_instrument(MamConsole* console, uint32_t output_id, int32_t source_id,
                                uint8_t channel, uint8_t cutoff_cc, uint8_t resonance_cc,
                                uint8_t env_mod_cc, const char* output_uid, int instrument,
                                const float* parameters, uint32_t parameter_count) {
    if (!console) return 0;
    try {
        console->bridgeError.clear();
        if (!output_uid || *output_uid == '\0' || output_id == 0 || source_id == 0) {
            console->bridgeError = "Select an available audio output and MIDI input.";
            return 0;
        }
        const LiveMidiControlMap controls{cutoff_cc, resonance_cc, env_mod_cc};
        if (channel < 1 || channel > 16 || !controls.valid()) {
            console->bridgeError = "MIDI channel or controller mapping is invalid.";
            return 0;
        }
        if ((instrument != static_cast<int>(LiveInstrument::Acid) && instrument != static_cast<int>(LiveInstrument::Poly)) ||
            !parameters || parameter_count != liveParameterCount) {
            console->bridgeError = "Instrument or sound parameter layout is invalid.";
            return 0;
        }
        const auto selected = static_cast<LiveInstrument>(instrument);
        std::array<float, liveParameterCount> values{};
        for (const auto& parameter : liveParameters) {
            const auto index = static_cast<size_t>(parameter.id);
            const float value = parameters[index];
            const bool supported = parameterSupported(selected, parameter.id);
            if ((supported && !validLiveParameter(selected, parameter.id, value)) ||
                (!supported && value != parameter.defaultValue)) {
                console->bridgeError = std::string("Invalid sound parameter: ") + parameter.name;
                return 0;
            }
            values[index] = value;
        }
        LiveMidiOptions options;
        options.outputDeviceId = output_id;
        options.outputDeviceUid = output_uid;
        options.sourceUniqueId = source_id;
        options.channel = channel;
        options.gainDb = values[static_cast<size_t>(LiveParameter::GainDb)];
        options.seconds = 0;
        options.captureOutput = true;
        options.controls = controls;
        options.instrument = selected;
        options.initialSoundParameters = values;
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
    return mam_console_set_parameter_tracked(console, parameter, value) != 0;
}

uint32_t mam_console_set_parameter_tracked(MamConsole* console, int parameter, float value) {
    if (!console || parameter < 0 || parameter >= static_cast<int>(liveParameters.size())) return 0;
    try {
        return console->session.setParameterTracked(static_cast<LiveParameter>(parameter), value);
    } catch (...) { rememberException(console); return 0; }
}

MamCapture* mam_console_capture(MamConsole* console, const char* context_json) {
    std::unique_ptr<MamCapture> capture;
    try {
        capture = std::make_unique<MamCapture>();
        if (!console || !context_json) throw std::invalid_argument("Missing capture context");
        const size_t length = strnlen(context_json, 65537);
        if (length > 65536) throw std::invalid_argument("Capture context exceeds 64 KB");
        auto context = Json::parse(context_json, context_json + length);
        if (!context.is_object()) throw std::invalid_argument("Capture context must be an object");
        auto result = console->session.capture();
        capture->audio = std::move(result.audio);
        const auto& stats = result.state.stats;
        context["core_build"] = Json::parse(mamCoreBuildInfoJson());
        context["metadata_scope"] = "Control snapshot near export, not a frame-aligned parameter history";
        context["capture_source"] = "MAM renderer Float32 stereo after software gain/saturation; not microphone or measured interface output";
        context["session_at_export"] = {{"state", stateName(result.state.state)},
            {"instrument", static_cast<int>(result.options.instrument)}, {"channel", result.options.channel},
            {"output_name", result.state.device.outputName}, {"source_name", result.state.device.sourceName},
            {"hardware_buffer_frames", result.state.bufferFrames}, {"parameter_targets", stats.parameterValues},
            {"gui_targets_consumed", stats.guiParameterValues}, {"messages", stats.messages},
            {"parameter_revisions", stats.parameterRevisions},
            {"notes_started", stats.notesStarted}, {"faults", stats.faults},
            {"dropped_messages", stats.droppedMessages}, {"dropped_input_chunks", stats.droppedInputChunks},
            {"active_voices", stats.activeVoices}, {"held_keys", stats.heldKeys}, {"sustain", stats.sustain}};
        capture->context = std::move(context);
        return capture.release();
    } catch (const std::exception& error) {
        if (capture) { try { capture->error = error.what(); return capture.release(); } catch (...) {} }
    } catch (...) {}
    return nullptr;
}

const char* mam_capture_error(const MamCapture* capture) {
    if (!capture) return "No detached audio capture";
    return capture->error.empty() ? nullptr : capture->error.c_str();
}

char* mam_capture_export(MamCapture* capture, const char* wav_path) {
    try {
        if (!capture) throw std::invalid_argument("No detached audio capture");
        if (!capture->error.empty()) throw std::runtime_error(capture->error);
        if (!wav_path || *wav_path == '\0') throw std::invalid_argument("Choose a WAV output file");
        auto result = exportLiveCapture(capture->audio, wav_path, capture->context);
        result["status"] = "ok";
        return copyJson(result);
    } catch (const std::exception& error) {
        try { return copyJson({{"status", "error"}, {"error", error.what()}}); } catch (...) { return nullptr; }
    } catch (...) { return nullptr; }
}

void mam_capture_destroy(MamCapture* capture) { delete capture; }
}
