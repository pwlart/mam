# Native console and control boundary

The console is a SwiftUI macOS application controlling MAM's C++20 live
instruments: the existing monophonic Acid voice and a separate eight-voice Poly
synth. The UI depends on the Swift `ConsoleBackend` protocol.
Its initial `NativeConsoleBackend` implements that contract through a narrow
C ABI backed by an owned C++ `LiveSessionController`. DSP objects and Graph
storage never cross into Swift. There is no new Swift DSP implementation.

## Ownership and state

The app owns one ConsoleModel and one presentation-only ConsoleNavigation.
ConsoleView owns the status and visualization polling task across workspace and
inspector changes. The analyzer sits outside the workspace switch so its zoom
and display settings survive navigation. File panels call the same model
operations from every workspace. Parameter sliders release their edit state
when they leave the view.

The session controller owns one worker and one backend. Public commands only
validate/publish intent; device preparation, activation, verification and
cleanup run on the worker. Only successful audio activation publishes Running.
The CLI uses the same service, retaining finite duration and Ctrl-C handling in
its own wrapper. The GUI uses explicit Stop, and can run continuously.

CoreMIDI client ownership belongs to the process, not an inventory scan or a
playing session. Discovery, input monitoring and live playback share one lazily
created client. Successful creation is serialized and retained until process
exit; a failed creation leaves no cached handle and can be retried. Individual
sessions still disconnect and dispose their own input ports and callback state.
This follows Apple's warning that disposing an app's final MIDI client can
make subsequent client creation fail for that application.

Idle/Stopped/Failed can start only when cleanup permits it. Preparing and
Running can receive stop requests; Stopping must finish cleanup before reuse.
OS calls can block: cancellation is cooperative and does not promise a hard
shutdown deadline. A failed native cleanup latches process-wide quarantine;
another controller cannot bypass it. Retained disabled callback context stays
alive until process exit, and the app asks the user to quit before retrying.

The UI and its observed model live on the main actor. A serial native queue
owns the opaque bridge handle and JSON decoding; shutdown joins off the main
actor. There is at most one outstanding status poll. A separate export queue
handles detached snapshots and disk writes, so saving a clip does not occupy
the command queue. The audio callback uses bounded numeric commands, telemetry
and preallocated audio-history storage. It performs no UI calls, JSON, file
access, RPC, locks or Swift object management.

## Controls and compatibility

`LiveParameters.hpp` is the live control metadata authority: stable IDs,
units, ranges, defaults and instrument applicability. IDs 0..3 keep their
cutoff/resonance/envelope/output meaning; waveform, attack, decay, sustain,
release, glide, drive and tune extend the live subset to twelve parameters.
The UI reads native definitions rather than owning another range table.
Waveform IDs are discrete and instrument-specific; Acid accepts saw/square,
while Poly also accepts triangle/sine. Poly's envelope stages are not acid
controls. Unsupported combinations fail before activation/command admission.

Version 2 presets carry the instrument, all parameter values, channel and CC
map. Version 1 four-parameter presets migrate to Acid with the new values at
compatible defaults. Loading validates everything before applying anything.
Device selections are separate local preferences. Initial preset filter values
and the rest of the initial sound are admitted before audio activation, not
sent after the first notes. Instrument selection and preset loading require
a stopped session; they do not replace a playing engine underneath its callback.

Poly owns a fixed bank of eight voices with explicit note gates, envelopes,
sustain and deterministic stealing. It does not reuse the legacy sequencer's
automatic gate as keyboard note-off. The renderer keeps MIDI admission and
instrument processing on one audio consumer; the new bank adds no UI/DSP
shared ownership. Default Acid still uses its original gate/filter path.

Parameter requests coalesce in independent latest-value slots. The UI forwards
changes directly, independently of its status-poll cadence, with one command
in flight and a bounded pending set. Each accepted controller command has a
uint32 receipt; the renderer consumes its target and receipt together and
publishes the applied target/token atomically. Older telemetry cannot replace
a later requested value while that receipt is still pending. Admission is not
application: the UI retains requested values until the corresponding renderer
receipt is observed. This fixes a reproduced stale-snapshot rollback; it does
not by itself prove the cause of a user's historical audible observation.

MIDI retains its own inbox and event ordering. GUI controls apply before MIDI
at the same block boundary, so incoming mapped MIDI controls win that conflict.
Applied targets and consumed GUI receipts expose this distinction. They do not
represent the instantaneous value of a per-sample smoother. Panic clears the
voice, discards a bounded batch of complete queued MIDI messages and silences that block; fresh
notes can play afterward. Discarded messages are counted. Latest-block L/R
meters are distinct from the lifetime peak; they are not LUFS or true-peak meters.

Save an audio device UID and MIDI source unique ID, not an audio numeric ID.
Resolve against fresh inventory and verify the UID again during native startup.
A missing saved device remains unavailable. Do not silently switch to another
output. Changing a device/rate/buffer/layout while running fails the session;
automatic reconnection is future work.

## Controller input observation

The renderer observes complete messages on its selected channel and system
reset in the existing MIDI consumer. Each published block carries input gates
and velocities, sustain, eight voice slots with release flags, 128 last-received
CC values, raw 14-bit bend and a rolling sixteen-message history. An unseen
CC or bend is represented as null at the bridge. Panic clears playing state.
Raw CC and bend continue to describe the last input received during the session.
Voice pitches identify assigned notes, including release envelopes. Poly's
short steal fade has no separate assigned voice slot.

A fixed three-slot buffer gives the audio writer and control reader exclusive
slots. The writer publishes once by atomic exchange. Concurrent control
readers serialize with each other while acquiring a complete frame. Formatting
JSON and drawing the keys run outside the audio callback. The UI reads the
latest frame and counts displaced display events independently of MIDI inbox
loss. Transport and existing aggregate readings remain available when an older
backend omits the optional controller frame.

## Recent-output capture and build identity

GUI sessions allocate twelve seconds of stereo history before activation and
export at most the latest ten seconds. CLI/default sessions do not allocate
this buffer unless capture is explicitly enabled. The audio producer writes
post-gain Float32 output into fixed slots; no microphone or device input is
captured. Each slot publishes an atomic packed stereo frame and its absolute
generation, using an explicit sequentially consistent protocol. The completed
frame cursor advances only after a whole block. Snapshot readers make at most
three attempts, then report a capture-only busy/fault outcome without blocking
or stopping the renderer.

The controller retains owned history after backend cleanup so a stopped session
can be exported. A new start clears the prior history. Snapshot copying allocates
off-callback, and the detached result can outlive the live backend. Export
freezes the audio and associated context before opening the save dialog; Cancel
discards that detached snapshot. WAV/JSON serialization and publication run on
the separate export queue. Temporary files
remain private until complete; final publication refuses existing names and
cleans up only output owned by that export on failure. The sidecar is published
last. This is bounded diagnostic capture, not disk streaming or a recording of
the hardware output.

An export records exact PCM identity, rate/frame bounds, capture diagnostics and
Console/Core build identities. Its requested preset, pending controls and core
targets are observations at the Export click, not an event-aligned parameter history of
the complete clip. A waveform can be inspected independently of the UI reading;
neither establishes human listening acceptance or driver latency.

Core metadata is generated at build time and compiled into the native core.
Console metadata is captured separately during its build and bundled with the
app; the build checks for source changes before publication. Both carry version,
revision, exact tag when present and dirty state. UI labels report the two
records independently and flag mismatches. Runtime filesystem/Git state is not
used to relabel a loaded binary.

## Live signal visualization

The visualization reader reuses `AudioHistory` through a bounded recent-window
snapshot. It copies only the analysis window rather than the ten-second export
history. The controller takes an owned ring reference under its mutex, then
copies and analyzes outside that lock. FFT, waveform reduction, JSON and Swift
rendering stay outside the audio callback; no second producer or DSP mutation
is introduced.

Native analysis returns 256 min/max columns for each channel over about 80 ms,
plus twenty logarithmic 20 Hz–20 kHz band levels. A sample-rate-adaptive FFT uses
a Hann window and power normalization; L/R powers are averaged to preserve
opposite-phase content. The UI displays per-band RMS dBFS with a −90 dB floor;
wholly unavailable high-frequency bands are dimmed, and a partially available
band integrates only up to Nyquist. Native waveform amplitudes are preserved.
The view defaults to Auto magnification bounded to 1×–256×, with fixed 1×/4×/16×
choices. It labels the ± amplitude range, current visual gain and unscaled peak.
Louder transients reduce magnification immediately; increases use a one-second
release driven by observed audio-frame time. Silence/near-zero noise hold the
scale, and a new stream resets it. The first render computes a useful range
before the view's change callback. This affects drawing only: there is no PCM
normalization, EQ processing or sample-accurate display timing claim.

The model limits visualization polling to about 15 Hz and admits only one
request at a time. Session generations reject stale results after a new Start
or shutdown. Live is the default mode; explicit mode selection is idempotent,
so selecting Live again cannot invalidate its in-flight result. Hold suspends
visualization requests without suspending playback; resuming requests a fresh
frame immediately when the outstanding slot is free. Stop retains the last
view, and a new Start clears it and resets Live. The displayed audio position
comes from the observed end frame and session rate, not a free-running UI timer;
silent completed output is labelled separately from an unavailable snapshot. Display errors remain
separate from session failure. The waveform/spectrum and WAV export are separate
readers: holding a view does not hold the export history.

## Transport direction

The next user-facing work is musical: instrument choices, movement/effects,
chip/percussion, grooves and production. The separate engine process remains
planned after those initial musical improvements; it is not a prerequisite
for Poly. See the current [milestones](../plans/ROADMAP.md).

The maintainer has experience with gRPC and Cap'n Proto. The selected design
keeps transport separate from the service and UI; the initial bridge is local,
in-process and deliberately not a bespoke network protocol. The JSON used for
copying value snapshots is a private adapter format, not a stable RPC API.

For a supervised engine process, gRPC is the preferred candidate to validate:
its maintained Swift implementation supports modern concurrency and generated
contracts alongside C++ clients/servers. Cap'n Proto's C++ reference implementation
offers capability RPC, but its published language list does not currently list
Swift. That does not prove that no third-party Swift binding exists; it adds a
binding/maintenance question to the decision.

Before adding an RPC runtime, prove:

- A versioned typed service for inventory, metadata, start, stop, panic,
  parameter updates and status subscription. Use stable session IDs/generations
  so a late command cannot affect a later playing session.
- Distinguish accepted requests from applied parameters and completed shutdown.
  Start must not be blindly retried; cancellation/deadlines do not prove undo.
- Bound incoming command work and outgoing telemetry. Coalesce replaceable
  meter/control values; never drop note/trigger events silently. Stalled clients
  must not block audio or accumulate unlimited messages.
- A locally supervised helper with controlled endpoint access and a documented
  stop policy on owner disconnect, crash, hang or app quit. No public listener
  or remote-control claim is implied by this plan.
- Pin versions/licenses/provenance and provision dependencies explicitly;
  ordinary core builds and tests remain offline and device-free.

Audio remains in the engine process. Neither gRPC nor Cap'n Proto belongs in
the audio callback. Shared-memory audio transport, remote audio streaming and
plugin isolation would need their own requirements and verification.

## Acceptance

Generated tests cover lifecycle cancellation, repeated starts, faults and
quarantine; renderer tests cover parameter validity, panic, concurrent ingress
and meter reset. Saved pre-change MIDI renders check unchanged sound. Swift
fixtures cover device identity, unavailable selections, schema decoding and
presets without hardware. Native sanitizer checks remain separate from GUI
build/model checks. The final live audition verifies actual routing, key
release, controls, start/stop and app quit; software checks cannot accept it.

The Acid + Poly milestone additionally requires generated chord/release/sustain
and voice-stealing cases, parameter bounds/discrete choices, version 1 preset
migration and version 2 round trips. Preserve saved default-acid PCM comparisons
independently from tests of the new sound. Hardware listening acceptance for
Poly and the expanded controls remains pending.

## References

- [Swift and C++ build setup](https://www.swift.org/documentation/cxx-interop/project-build-setup/)
- [Apple MIDI client lifetime](https://developer.apple.com/documentation/coremidi/midiclientdispose(_:))
- [gRPC Swift 2](https://www.swift.org/blog/grpc-swift-2/)
- [Cap'n Proto language implementations](https://capnproto.org/otherlang.html)
- [Engine contract](ENGINE-CONTRACT.md) and [roadmap](../plans/ROADMAP.md)
