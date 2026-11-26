#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Control-thread boundary. Serialize calls on one non-audio queue. Creation is
// inert; only start activates devices. Destroy requests stop and joins cleanup,
// so it must never run on the UI/audio thread. No C++ exception crosses this API.
typedef struct MamConsole MamConsole;
MamConsole* mam_console_create(void);
void mam_console_destroy(MamConsole* console);

// Returned UTF-8 JSON is caller-owned; free with mam_console_free_string.
// Null means allocation/serialization failed. Never call from an audio callback.
char* mam_console_inventory_json(void);
char* mam_console_parameters_json(void);
char* mam_console_snapshot_json(MamConsole* console);
void mam_console_free_string(char* text);

// Explicit output/source IDs from current inventory. No device-setting changes,
// MIDI transmission, or default-device fallback. Runs until stop or a fault.
int mam_console_start(MamConsole* console, uint32_t output_id, int32_t source_id,
                      uint8_t channel, float gain_db, uint8_t cutoff_cc,
                      uint8_t resonance_cc, uint8_t env_mod_cc, const char* output_uid,
                      float cutoff_hz, float resonance, float envelope_mod);
void mam_console_stop(MamConsole* console);
void mam_console_panic(MamConsole* console);
int mam_console_set_parameter(MamConsole* console, int parameter, float value);

#ifdef __cplusplus
}
#endif
