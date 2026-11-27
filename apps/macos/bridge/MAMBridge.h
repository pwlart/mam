#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Control-thread boundary. Serialize calls on one non-audio queue. Creation is
// inert; only start activates devices. Destroy requests stop and joins cleanup,
// so it must never run on the UI/audio thread. No C++ exception crosses this API.
typedef struct MamConsole MamConsole;
typedef struct MamCapture MamCapture;
MamConsole* mam_console_create(void);
void mam_console_destroy(MamConsole* console);

// Returned UTF-8 JSON is caller-owned; free with mam_console_free_string.
// Null means allocation/serialization failed. Never call from an audio callback.
char* mam_console_inventory_json(void);
char* mam_console_parameters_json(void);
char* mam_console_snapshot_json(MamConsole* console);
// Read-only bounded waveform/spectrum analysis on the serialized control queue.
// Errors are independent of session state; never call from an audio callback.
char* mam_console_visualization_json(MamConsole* console);
void mam_console_free_string(char* text);

// Explicit output/source IDs from current inventory. No device-setting changes,
// MIDI transmission, or default-device fallback. Runs until stop or a fault.
int mam_console_start(MamConsole* console, uint32_t output_id, int32_t source_id,
                      uint8_t channel, float gain_db, uint8_t cutoff_cc,
                      uint8_t resonance_cc, uint8_t env_mod_cc, const char* output_uid,
                      float cutoff_hz, float resonance, float envelope_mod);
// Extended sound selection. Instrument and parameter IDs come from metadata.
// Supply exactly the complete parameter array in ID order; inactive parameters
// retain their metadata defaults. The array is copied before this call returns.
// Instrument selection belongs to a new session, never a playing-session edit.
int mam_console_start_instrument(MamConsole* console, uint32_t output_id, int32_t source_id,
                                uint8_t channel, uint8_t cutoff_cc, uint8_t resonance_cc,
                                uint8_t env_mod_cc, const char* output_uid, int instrument,
                                const float* parameters, uint32_t parameter_count);
void mam_console_stop(MamConsole* console);
void mam_console_panic(MamConsole* console);
int mam_console_set_parameter(MamConsole* console, int parameter, float value);
uint32_t mam_console_set_parameter_tracked(MamConsole* console, int parameter, float value);

// Detach on the control queue; export/destroy on an independent I/O queue.
// A capture owns its PCM and does not borrow the console or a device backend.
MamCapture* mam_console_capture(MamConsole* console, const char* context_json);
// Null on success; otherwise borrowed UTF-8 valid until capture destruction.
const char* mam_capture_error(const MamCapture* capture);
char* mam_capture_export(MamCapture* capture, const char* wav_path);
void mam_capture_destroy(MamCapture* capture);

#ifdef __cplusplus
}
#endif
