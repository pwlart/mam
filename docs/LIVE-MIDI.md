# Play the live acid voice

`mam live midi` connects one explicitly selected MIDI input to a monophonic
acid voice and one explicitly selected stereo audio output. It produces sound.
It is a first keyboard-playing mode, separate from graph/session sequencing,
offline renders and the read-only [hardware monitor](HARDWARE-DIAGNOSTICS.md).
The [macOS console](MACOS-CONSOLE.md) additionally offers an eight-voice Poly
instrument. That selection is not a new `live midi` command-line option; this
guide describes the CLI's unchanged acid mode and its shared device lifecycle.

## Start a short session

Build the default executable, then run the helper from the repository root:

```sh
bash tools/play_midi.sh
```

The helper saves a fresh inventory and build identity, then shows defaults for
the audio device `id` and MIDI source `unique_id`. **Press Return at each prompt
to accept its displayed default**, or enter another ID. Type `q` to cancel;
end-of-input also cancels. The second answer starts a 60-second session on
channel 1 at -18 dB software gain. Start
with low speaker/headphone volume. Play/release notes and use the pitch wheel;
Ctrl-C stops early. The helper saves startup/final JSON Lines and stderr under
ignored `build/live-midi-checks/`, retaining the final record after Ctrl-C.

The audio default is the current system default if it is alive and has at least
two output channels. The MIDI default is the first online source whose reported
model matches the selected audio interface name; otherwise a sole online source
is used. Multiple unmatched sources require an ID. The displayed name and ID
make the first-port choice visible; they do not identify the keyboard behind a
DIN cable. Defaults are resolved from each fresh inventory, not stored device
numbers. The helper uses macOS `plutil`, with no Python/jq dependency, and trims
surrounding pasted whitespace. Native `mam live midi` still requires explicit IDs.

For a DIN keyboard through an interface, choose the interface's MIDI source.
The keyboard needs no MIDI return connection. Output audio goes to the selected
interface's speakers/headphones. Check current IDs using `mam hardware list`;
do not assume an ID remains assigned to the same device after reconnecting.

Equivalent explicit command, using **placeholder IDs** to replace:

```sh
./build/default/mam live midi --source-id 12345 --output-device-id 42 \
  --seconds 60 --channel 1 --gain-db -18
```

Source and output IDs and duration are required. Source IDs are nonzero signed
32-bit integers; audio IDs are nonzero unsigned 32-bit integers. Duration is
1..300 seconds, channel 1..16 and gain -60..-6 dB. Help and invalid arguments
never activate devices. There is no default-output fallback or MIDI transmission.

## Keyboard behavior

The voice uses MAM's existing TB303-style oscillator/filter in legacy mode,
with a separate amplitude gate: 5 ms full-scale attack and 40 ms full-scale
release slopes (lower velocities reach their targets sooner). The old sequencer
ADSR/gate behavior is unchanged. This avoids treating its automatic gate as a
keyboard note-off implementation. Output is softly limited and bounded by the
selected gain, with the mono voice duplicated to stereo.

| Input on selected channel | Result |
| --- | --- |
| Note-on | Most recently pressed note wins; velocity controls amplitude |
| Note-off / zero-velocity note-on | Release that key; return to the newest remaining held/sustained note |
| Repeated note-on for the same key | Retrigger/update velocity; one release clears the key |
| Pitch bend | +/-2 semitones without retriggering the envelope |
| CC64 | Sustain on at 64..127, off at 0..63 |
| CC1 | Filter-envelope amount |
| CC74 | Filter cutoff, 80..8000 Hz |
| CC71 | Resonance, capped at 0.6 |
| CC120 | Immediate all-sound-off panic |
| CC123 | All notes off, respecting sustain |
| CC121 | Reset mapped controllers and pitch; release sustain |
| MIDI System Reset | Panic and reset mapped controllers |

Other channels, unmapped controls, aftertouch and system messages are ignored
and counted. SysEx payload is skipped by the decoder. No factory knob mapping
is assumed. This mode is not polyphonic, MPE, MIDI-learn or a generic live rack
host. Controller values are smoothed; pitch uses the voice's glide.

## Assign your controller knobs

The helper and native `mam live midi` command accept `--cutoff-cc`,
`--resonance-cc` and `--env-mod-cc`. Defaults remain **74 / 71 / 1**.
For example, if your controller sends CC70, CC71 and CC21:

```sh
bash tools/play_midi.sh --cutoff-cc 70 --resonance-cc 71 --env-mod-cc 21
```

Return still accepts the displayed audio/MIDI defaults. The console names the
selected controls, and startup JSON records them in `control_map`. This example
is an explicit assignment, not a factory preset or automatic MIDI learn. Find
the messages your own knobs send using the input-only hardware monitor.

Routes must be distinct integers from 0 to 119, excluding CC64. A reassigned
parameter responds only to its selected CC; its old CC is ignored unless
assigned to another parameter. The full map is validated after parsing, so
swapping routes is allowed. Invalid or conflicting routes fail before device
discovery/playback. CC64 sustain and CC120/121/123 panic/reset/note-release
behavior remain fixed. Parameter ranges, smoothing and default sound are
unchanged; this configures message routing only, for the current session.

Run `bash tools/play_midi.sh --help` for the helper options without activating
hardware.

Each pitch has one pressed state. This deliberately replaces the original
counted-hold behavior: duplicated note-ons followed by a single key release
could otherwise leave a note playing indefinitely. Sustain still retains a
released key until CC64 goes off; other held keys still use last-note priority.

## If a note keeps sounding

Ctrl-C stops the session; CC120 on the selected channel silences all notes.
The final log includes `renderer_before_shutdown`, captured before cleanup
clears the voice, alongside the existing post-cleanup `renderer` counters.
Release all keys before stopping when investigating an unwanted held tone.

- `duplicate_note_ons` counts retriggers while that pitch is already pressed.
- `note_offs` counts ordinary and zero-velocity note-on releases;
  `unmatched_note_offs` counts those with no pressed key to release.
- `held_keys`, `sustained_keys`, `active_note` (-1 means none), `sustain` and
  `amplitude_active` describe one coherent voice snapshot. The active note can
  already be -1 during the short amplitude release tail.

The voice snapshot is from the latest completed block available when sampled;
cumulative counters may advance independently. It is not a performance trace.
Sustained keys with `sustain: true` point to pedal/controller state; held keys
after physical release suggest a missing release or controller latch. These
values describe MAM's received state, not what the player's hands are doing.
When held/sustained counts are zero and `amplitude_active` is false, this voice
outputs exact zeros. An earlier aggregate-only report cannot establish why a
tone persisted. No automatic note timeout is used: intentional long notes and
sustain remain supported.

## Timing and ownership

CoreMIDI callbacks only decode/admit into the existing bounded inbox. One audio
callback consumes up to 256 messages at each block start and owns all voice
state. There is no second producer on the sequencer's SPSC command queue.
Events keep admitted order but apply at block boundaries: packet host ticks
are not mapped to individual audio frames. Very short notes entirely within
one batch can be silent. Backlog adds blocks of delay; this is not a measured
latency or sample-accurate scheduling claim.

Any reported queue loss, stream discontinuity, malformed/interrupted MIDI,
invalid audio buffer or nonfinite DSP latches a fault and silences the voice.
The session stops rather than risking a lost note-off holding a note. A fresh
session is needed after a fault. A stop request also silences subsequent blocks.
The callback performs no JSON formatting or console/file I/O. Generated tests
cover the shared device-free processing path, not all operating-system calls.

## Device and session lifecycle

The new path uses an explicitly selected HAL output at the device's current
nominal sample rate. It does not set the hardware rate, buffer size or system
default device. Startup reports the hardware rate/buffer separately from the
AudioUnit's Float32 stereo client format and maximum callback capacity. An
AudioUnit format is not a claim about converter bit depth.

The control loop uses a wall-clock duration and a callback-progress watchdog.
Only successful callbacks with nonzero frames count as progress; a one-second
startup/stall window detects an output that never begins or stops calling back.
It checks the selected endpoints and stops on disappearance or format/buffer
change; there is no automatic restart or output substitution. Callback compute
budget overruns are diagnostic observations, not measured driver underruns.
Blocking OS setup/cleanup or output can exceed the requested window; this is
not a hard process shutdown deadline.

If AudioUnit disposal fails or an audio callback remains active after the cleanup
wait, the CLI reports incomplete cleanup and retains its callback context until
process exit. It deliberately avoids freeing memory a callback could still use.

The DIN cable behind an interface cannot be monitored for physical presence.
Unplugging only that cable may leave the interface endpoint available; use
Ctrl-C or CC120 to stop a held note, and keep the session duration bounded.
No active-sensing timeout or reconnect recovery is claimed.

Local logs may contain device identifiers. Keep them ignored; public tests
use generated input. A valid final record matters. Software tests and a
completed callback session do not establish that a listener heard the output,
that every hardware control works, or that end-to-end latency was measured.

One UR22C / Xboard25 session on 26 November 2026 confirmed basic audible key
operation and silence after release at revision a09ea4f. The listener confirmed
that the previously reported background tone disappeared. This does not qualify
every controller or device. Configurable CC routing needs its own local check.

The console's Poly instrument adds wider voice support. Timestamp-to-frame
mapping and recovery behavior remain future work with separate evidence;
adding voices does not change the current MIDI timing policy.

## Graphical control

The [macOS console](MACOS-CONSOLE.md) provides the same acid voice and a separate
eight-voice Poly synth through the shared owned session controller. It adds
waveform, glide, drive and tuning controls, plus Poly ADSR controls and portable
instrument presets. Instrument/preset changes require a stopped session;
sound controls can change while playing. Its explicit Start/Stop mode can run
continuously; this does not change the CLI's 1..300-second limit. Existing
`live_started` CLI records remain preactivation reports for compatibility;
the GUI's Running state confirms successful AudioUnit activation. Additional
final fields include restart permission and renderer meter/control telemetry.
