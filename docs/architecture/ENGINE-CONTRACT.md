# MAM execution contracts

This separates current guarantees from the rules new work must satisfy.
It adapts the ownership/testing discipline in the author's nodeFlow guides
to an audio engine. It does not claim that MAM's legacy realtime path already
meets a hard realtime contract. Detailed findings: [nodeFlow adoption](../plans/NODEFLOW-ADOPTION.md).

## Current execution boundaries

| Boundary | Current behavior | Constraint for changes |
| --- | --- | --- |
| CLI/control | Loads JSON, constructs graphs, starts/stops workers and devices | Validate before activation; do not mutate a running graph from another thread |
| Offline graph render | Serial/parallel schedulers process mutable node state | One invocation per node at a time; join work before reading final results |
| Offline session repetition | Partition requested frames, reset/render each nonempty segment, concatenate complete interleaved frames | Preserve declared reset/tail/statistics policy; separate placement corrections from planning and musical timing |
| Native stem render | Fixed manifest order; bounded PCM reads/writes; integer frame placement | Preserve source windows, summation order and format contracts; publish completion last |
| Python jobs | Separate optional process, timeout, strict job schema, provenance/cache | File-based boundaries; no Python execution or package installation in the callback |
| Hardware diagnostics | Read-only inventory and explicitly selected input-only MIDI monitoring | Bounded callback storage, explicit losses, no audio activation or second producer on the audio command queue |
| Live MIDI instruments | Explicit MIDI input and HAL stereo output; legacy Acid or fixed eight-voice Poly selected before activation | One audio consumer owns instrument/voice state; bounded block-boundary input, fail-stop on loss, wall-clock duration/watchdog; no legacy queue producer |
| macOS console | SwiftUI values/commands through a replaceable backend and native C adapter | UI calls stay off audio; one owned session worker performs device lifecycle; restart requires completed cleanup |
| Recent-output capture | GUI-only preallocated stereo ring; detached WAV/JSON export | Single audio producer, bounded snapshot retries, separate disk queue; capture failure never stops playback |
| Live waveform/spectrum | Read-only recent output, L/R envelopes and twenty frequency-energy bands | Bounded recent snapshots and off-callback analysis; one visual request in flight; no EQ processing or audio mutation |
| Realtime callback | Prepared graph/session paths use fixed routing/buffers and bounded numeric telemetry | No lazy allocation, locks, waits, file/network I/O or formatting; custom nodes need independent validation |

The device-free callback harness measures first/variable blocks and detects C++
allocations and stdout/stderr writes in its fixtures. It does not monitor all C
allocators, system calls or waits and cannot establish glitch-free device playback
or safety of concurrent live edits. See [prepared realtime](PREPARED-REALTIME.md).

[Hardware diagnostics](../HARDWARE-DIAGNOSTICS.md) reports hardware properties
separately from client stream formats and measurements. A capture deadline is
independent of incoming messages; platform calls or blocking output can still
delay exit. Discovery and generated MIDI tests do not verify a physical device.

[Live MIDI](../LIVE-MIDI.md) retains the existing acid oscillator/filter and
separate keyboard gate for the CLI/default instrument. The console can also
select a new eight-voice Poly instrument with explicit keyboard envelopes and
fixed voice storage. Instrument selection is a stopped-session boundary; live
parameter requests do not replace a running instrument or mutate graph topology.
Legacy sequencing behavior remains separate. Packet timestamps are not mapped
to frames: a bounded batch is applied at each callback boundary.
The HAL path selects an explicit output at its current rate and reports client
format separately. It does not change hardware defaults/rate/buffer settings.

The [console controller](CONSOLE-ARCHITECTURE.md) is shared with the live CLI.
Continuous GUI playback still has callback-progress monitoring; CLI sessions
retain finite limits. GUI parameter slots coalesce independently of the MIDI
queue. A failed native disposal quarantines the process rather than freeing an
active callback or allowing repeated retained contexts. Audio remains in the
native backend; the planned RPC transport is not implemented or used by callbacks.

Console commands carry controller receipts through the bounded handoff. The
renderer consumes value/token together and publishes an atomic applied target
with the consumed receipt. The UI sends changes immediately, coalesces pending
updates, and protects newer requested values from older snapshots until their
receipt is observed. MIDI may subsequently override a mapped target in the same
block; acknowledgement does not promise that the GUI value wins. Applied target
telemetry is distinct from per-sample smoothing and from an audible judgment.

GUI capture allocates twelve seconds of stereo slots before activation and
snapshots at most ten seconds of complete post-gain software output. Packed
frames and slot generations are atomic, with a whole-block completed cursor.
Readers never borrow writable plain sample storage, wait on the audio producer,
or allocate from its callback. They either return a detached exact snapshot or
fail after a bounded number of attempts. Faulted capture preserves its last
complete history and reports dropped capture frames; it does not fail playback.
Stopped history remains owned until a new session starts. Export freezes audio
and context before destination selection; cancellation discards the detached
snapshot. It serializes Float32 WAV and JSON away from the audio/control queues,
refuses overwrite and labels context as observations at the Export click rather
than a parameter event log.
It records no microphone input and makes no hardware-output or latency claim.

Live visualization reads only a bounded recent portion of that same history.
The audio producer is unchanged. Snapshot copying, Hann FFT, stereo power
aggregation and waveform reduction run off-callback; display requests are
limited to about 15 Hz with one outstanding. Twenty logarithmic 20 Hz–20 kHz
bands report RMS dBFS energy, with unavailable Nyquist ranges indicated. The
256-column L/R waveform preserves native amplitudes; the view applies explicit
bounded Auto magnification by default or fixed 1×/4×/16× zoom, labels its range
and unscaled peak, and flags off-scale peaks. Auto uses observed frame time for
gradual gain increases and protects the first frame of a louder transient.
Zoom affects neither stored PCM nor spectrum levels. Hold affects display
updates only; Stop retains the view, and a new Start clears it. Neither this
analysis nor a failed visualization read changes sound or ends playback.

Console and core identify their own build-time version/revision/tag/dirty state.
The core identity is compiled; console metadata is bundled. Runtime Git or a
later checkout change cannot redefine the identity of a loaded application.

The live parameter contract defines instrument applicability as well as stable
IDs, ranges and defaults. Unsupported controls and fractional waveform IDs
are rejected before activation/command admission. A complete initial sound is
validated before any of its values are applied. The Poly voice allocator has a
fixed capacity of eight; note stealing is deterministic and counted, and a
stolen held key is not resurrected when another key is released. Poly release
and sustain behavior are distinct from Acid's last-note-priority gate.

The [offline session contract](OFFLINE-SESSIONS.md) defines remainder placement,
zero-loop behavior, output-size guards and last-segment statistics. Its corrected
frame/sample offsets are separate from CLI channel preservation: session export
now validates mono/stereo layouts before loading racks and uses the runtime
channel count in file metadata and frame reporting. Neither change integrates
rational timing into duration planning.

## Node and event ownership

- `prepare()` and storage allocation belong before processing. State is owned
  by the node's processing path; control changes cross an explicit event or
  stopped-engine boundary. `reset()` must not race processing.
- Node re-entry is forbidden by the intended scheduler contract. A debug
  guard and direct re-entry regression remain planned; no new universal guard
  is installed by the documentation alone.
- SPSC means exactly one producer and one consumer. `SpscCommandQueue<N>` has
  `N-1` usable entries; `push()` returns false when full. Every producer must
  handle that return. Queue publication uses acquire/release ordering.
- Commands must arrive in nondecreasing absolute `sampleTime`; draining stops
  at the first future command. Borrowed `nodeId`/parameter-name strings must
  outlive every queued command that references them.
- A full startup queue cannot be waited on while its consumer is stopped.
  Preparation must reject an unsupported preload or use bounded staged feeding.
- Note/trigger events must not be coalesced like meters. Latest-value behavior
  is appropriate for telemetry only when the declared contract permits it.
  Report refused/late events with counters outside the callback.

### Realtime scheduling policy

`EventSchedule` owns the immutable base events and strings, plus one heap cursor
per event. It must outlive queued commands even after all one-shots are exhausted.
Events are ordered by absolute frame, target, parameter-before-trigger type,
parameter ID, value and base insertion order. Repetition does not reset this
ordering. Zero period means one-shot; uint64 timestamp overflow ends a repetition.

Before audio activation, the exclusive three-second initial horizon must fit
16,383 session entries or 2,047 single-graph entries. Excess density is rejected;
no consumer wait occurs. Later pumps accept at most queue capacity per invocation,
leave a refused event pending and
check cancellation. A future one-shot cannot overtake earlier recurring events.
The producer's polling interval is not a deadline guarantee. Finite graph
schedules use an exclusive end frame; empty/zero-period inputs do not spin.

Late commands are delivered at the next available block start, preserving their
original timestamp groups. Crossfader controls and parameters precede triggers
within each group. Every adjusted command increments a counter reported by the
control thread. Missed timing is audible degradation, not sample-accurate recovery.
Stopping joins the producer, stops audio, closes metrics, then releases borrowed
inputs. Startup failure never activates a partially primed queue.

Both realtime routes use snapshot draining into fixed storage. Work is bounded
by the prepared graph/session size, queue batch and block capacity. Arrivals
after the snapshot remain queued. Oversized or invalid blocks are silenced and
counted without growing buffers; node failures invalidate prepared processing.
The control loop stops after faults rather than waiting for a stalled sample
clock. Telemetry overflow counts dropped diagnostics without dropping music.
The supplied harness does not establish hard realtime deadlines for all nodes.

## Time, randomness and types

`SampleTime` is a uint64 frame position. Keep frame indices/counts integer;
Float32 audio does not imply Float32 timing or identity. Beats, frames, seconds,
linear gain, dB, Hz and channel layouts are distinct quantities. Conversions
belong at validated boundaries, with explicit rounding and parity tests.

Use sample positions for DSP time; wall-clock time is for deadlines/diagnostics.
Legacy fractional-step truncation remains an open transport issue. Musical
session-command conversion also needs correction when actual device rate differs
from requested rate: its bar-frame metadata is used before rack rescaling.
The standalone [rational clock](TIMING.md) defines exact absolute conversion
and overflow handling, but transport/playback do not use it yet. Repeated musical
events must eventually retain fractional phase rather than add rounded periods.
Native chip/clap noise now has node-owned state and a versioned root/scope/ID
seed derivation. CLI seeds apply to graphs and every session rack; reset replays
the configured stream. Chip noise and explicitly seeded clap output intentionally
change from the formerly ineffective seed behavior. Unseeded clap samples remain
compatible. See [randomness](RANDOMNESS.md) for exact algorithms, reset/loop
boundaries and migration evidence. Preserve printed buses for historical sound.

## Failure and completion

Offline workers use bounded nonblocking admission and futures for values or
exceptions. Closing rejects new work; drain completes accepted jobs, while
cancel-pending settles queued jobs with a typed cancellation. Running code must
finish normally. Parallel render failures wait for all accepted siblings and
callable cleanup before releasing inputs, then clear partial output. A new
render rebuilds topology/buffers. See [worker lifecycle](OFFLINE-WORKERS.md) for
ownership, reentry and the absence of a hard shutdown deadline.

Offline exceptions stop a job; partial files without a valid successful result
manifest are not finished output. Existing destinations are refused. Native
stem results now include the binary's build identity; continue recording source,
recipe and audio hashes because a Git revision alone does not prove provenance.

Do not copy nodeFlow's throwing/blocking node pattern into an audio callback.
Validate predictable errors off the callback; an eventual realtime fault path
needs a bounded silence/bypass policy and a preallocated diagnostic channel.
Prepared render paths now return status, silence the supplied block and count
faults. Node exceptions can themselves allocate or unwind; this containment is
not a universal exception-safety/deadline guarantee for arbitrary nodes.

Distinguish request accepted, job completed, comparison passed, musical choice
accepted and publication authorized. Timeouts and process exits do not grant
artistic acceptance. Review and release decisions follow [contributing](../../CONTRIBUTING.md) and [governance](../../GOVERNANCE.md).

## Verification

Use generated fixtures to test node math without a device, then test scheduler
parity and failure paths. Assert frame boundaries and event ordering explicitly.
When threads are involved, use condition/barrier handshakes and bounded deadlines;
join/drain before final assertions. Repeated sleeps are not a completion proof.

Default/debug tests exercise behavior and assertions. TSan exercises races in
the paths run; ASan/UBSan address different failure classes. A clean sanitizer
run never proves untested realtime paths safe. Keep original failure logs and
reproduction commands. Production audio experiments remain separate and opt-in.
