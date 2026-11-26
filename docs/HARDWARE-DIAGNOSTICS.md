# Read-only audio and MIDI diagnostics

MAM can list CoreAudio devices and CoreMIDI endpoints, and monitor one explicitly
selected MIDI 1 input. These commands do not open an audio playback/capture unit,
change device settings, transmit MIDI or connect incoming notes to instruments.
They are a first hardware-verification boundary, not a playable MIDI synth or
a physical latency measurement.

For the separate command that does produce sound, see [live MIDI](LIVE-MIDI.md).
It adds a deliberately selected output and one monophonic acid keyboard voice;
the read-only commands on this page retain their behavior.

## Run locally

Build the default executable, then run from the repository root:

```sh
./build/default/mam hardware list
bash tools/check_hardware.sh
```

The interactive helper creates a fresh ignored directory under
`build/hardware-checks/`, saves build identity and inventory, and prompts for an
exact MIDI source `unique_id`. Press Return to finish after discovery. Otherwise
it captures 30 seconds of input as JSON Lines and displays each decoded message.
Ctrl-C stops the monitor early. No source is selected automatically.

The equivalent monitor command is below; **12345 is an example**, to be replaced
with the source ID returned by your inventory. Negative signed IDs are valid.

```sh
./build/default/mam hardware midi-monitor --source-id 12345 --seconds 30
```

Both flags are required. The source ID must be a nonzero signed 32-bit integer;
duration must be finite and between 1 and 300 seconds. Unknown/duplicate options,
overflowing values and missing arguments fail before opening device services.
`mam hardware --help` also avoids device-service calls. Native tests use generated
messages and injected services; they do not monitor the user's MIDI equipment.

## Inventory interpretation

`hardware list` emits one JSON document with `schema_version: 1`, separate
`audio` and `midi` results, and a combined status. Successful discovery may
return empty lists. That means this process sees no endpoints, not that a
specific interface was tested or disconnected. Run from the normal Mac Terminal
when a restricted process cannot reach the desktop's audio/MIDI services.

Audio entries report device ID/UID, name/manufacturer, default-device selection,
alive state, **hardware nominal sample rate**, advertised rate ranges, hardware
buffer size/range and input/output channel counts. Reported device latency and
safety offsets are in frames. They exclude other stream/software/converter
contributions and are not measured round-trip latency. Missing/failed properties
are null with an explicit error; absent channel directions have null latency
fields without inventing a zero-delay path. Queries are a snapshot: a device
can disappear or change between reads.

MIDI entries report sources and destinations with unique IDs, display names,
manufacturer/model and offline state where available. Discovery never connects
to an input or sends to a destination. Property failures remain visible as
partial results. The monitor requires exactly one matching available source;
it does not guess by a partial name or substitute another endpoint.

Discovery and live/monitor sessions share one process-owned MIDI client.
An inventory refresh does not dispose it: Apple's CoreMIDI API warns that
disposing the last client can prevent subsequent creation in the same app.
The OS releases it at process exit. Monitoring still disconnects and disposes
its own input port; discovery never connects one. Failed client creation can be
retried without caching an invalid handle.

## UR22C and Xboard 25 test procedure

For a DIN cable from the keyboard's MIDI OUT to the interface's MIDI IN, select
the **UR22C source** in the inventory. It will not normally identify the keyboard
behind that cable. Power the keyboard independently as required; MIDI DIN does
not supply its power. An additional USB MIDI connection may expose a separate
Xboard endpoint; select one path deliberately to avoid confusing duplicates.

During capture:

1. Play/release each key, then repeat with soft and firm velocity. Confirm note
   numbers, channel and corresponding note-off messages, including note-on with
   zero velocity when used as note-off.
2. Apply pressure after pressing keys; inspect channel-pressure messages.
3. Move pitch and modulation wheels, then release pitch to centre. Pitch bend
   reports raw 0..16383 values and the signed value around centre 8192.
4. Turn each of the 16 knobs. Record the observed controller number, channel and
   range; do not assume factory mappings or change keyboard presets to fit a test.
5. If a pedal is connected, inspect its press/release messages separately.

The Xboard manual describes velocity/aftertouch, wheels, programmable knobs,
pedal options and MIDI-output versus Thru mode. This guide does not require its
old editor software or perform firmware updates. See the manufacturer's
[Xboard manual](https://files.creative.com/manualdn/Manuals/TSD/11693/0x3ABF2A01/XBoard_En.pdf)
and [UR22C manual](https://download.steinberg.net/downloads_hardware/UR-C/Manuals/UR22C_Operation_Manual_English.pdf).
Actual ranges and mapping depend on the selected keyboard patch/settings.

## Capture records, ownership and limits

The monitor emits `monitor_started`, `midi_message` and `monitor_finished`
records, each with `schema_version: 1`. The start record is flushed before the
control loop. Events retain the original status/data bytes, one-based MIDI
channel where applicable and decoded note/controller/pressure/pitch values.
Zero-velocity note-on is labelled note-off while preserving its raw bytes.

`packet_host_time_ticks` comes from CoreMIDI, preserving zero when provided.
For a message spanning chunks it is the timestamp associated with its start;
running-status messages begin at their first data byte. The start record includes
the host timebase. `reported_after_start_seconds` is measured on the reporting
thread: it includes buffering/output delay and **is not keypress latency**.
There is no MIDI-to-audio frame-clock mapping or jitter claim in this milestone.

The pure decoder keeps only bounded message state, handles running status and
interleaved realtime bytes, and skips SysEx payload while counting its bytes.
The monitoring inbox holds at most **1023 complete messages**. Concurrent input
chunks use a non-waiting admission gate; rejected chunks are counted. Gaps or
reordered admissions reset decoder state and increment `stream_discontinuities`.
The single reporting consumer drains bounded batches. This inbox is separate
from the audio engine's SPSC command queue; it never adds a second audio producer.

JSON formatting/output happens on the control thread. Callback state is retained
by the CoreMIDI receive block through disconnect/disposal; an acceptance gate
prevents later callbacks from adding data during shutdown. Shutdown checks active
callbacks for up to one second and reports incomplete shutdown instead of
claiming a final clean snapshot. Shared ownership protects state if a callback
still finishes later. These are source/test boundaries, not universal realtime
or OS shutdown guarantees.

The capture loop uses a steady-clock deadline independent of incoming MIDI.
It checks source availability periodically and performs a bounded final drain.
**Blocking output and platform setup/disposal can exceed the capture window**;
the seconds argument is not a hard process timeout. Keep output local and avoid
slow pipe consumers. Ctrl-C stops the loop but cannot interrupt an arbitrary
blocking OS call.

The final record includes counts for observed messages, full-queue drops,
rejected chunks, stream discontinuities, skipped SysEx, malformed bytes and
interrupted messages. Loss/discontinuity, source loss or cleanup failure returns
an incomplete result. Malformed/interrupted counters remain diagnostics;
`completed` describes the capture lifecycle, not MIDI validity, correct playing,
or hardware acceptance. An empty capture does not establish that any keyboard
control was received.

| Exit | Meaning |
| --- | --- |
| 0 | Help, complete discovery, or monitor lifecycle completed without reported transport loss; Ctrl-C may end early |
| 1 | Partial/failed discovery, unavailable source, incomplete capture, output or runtime failure |
| 2 | Invalid CLI usage; device services were not called |

Actual inventory and MIDI logs can contain device UIDs, names and performance
events. Keep them local under ignored build directories; public fixtures are
generated. A valid end record and exit status matter: output that ends early
without a summary is not a completed capture.

## What remains before playback verification

The current audio renderers still select the system default output. The live
single-graph path requests 48 kHz stereo; live sessions use the CLI sample-rate
option. Their AudioUnit client-format query does not establish the hardware's
nominal rate or rule out conversion. There is no explicit device/buffer selector.
Existing `xruns` describe graph processing-budget overruns, not measured driver
underruns or the complete callback deadline.

The separate live MIDI path now has deliberate output selection, client/hardware/
buffer reporting, callback compute timing, a wall-clock watchdog and explicit
note-off/sustain/panic. These do not retrofit the legacy graph/session routes
described above. Input is block-quantized; timestamp-to-frame mapping and
reconnect recovery remain future work. It stops on overflow or endpoint change.
Physical loopback testing needs a capture path. None of these capabilities are
implied by device discovery or a successful MIDI monitor session.
