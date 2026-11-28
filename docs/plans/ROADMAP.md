# Community roadmap

0.1.0 is a community preview. These priorities describe the selected direction,
not promised dates. On 27 November 2026 the maintainer brought playable musical
features ahead of a separate engine process: more voices, sound choices and
movement are the next product goal.
Issues should carry a small reproducer and the acceptance evidence below.
See [governance](../../GOVERNANCE.md) for how changes are reviewed.

The maintainer subsequently confirmed the current console works and requested
repository independence, a more focused UI and an Xboard-inspired MIDI surface.
The [standalone console/MIDI plan](STANDALONE-CONSOLE-MIDI.md) stages that
work: documentation ownership, UI extraction/layout, read-only controller HUD,
maps/Learn, then internal virtual playing and explicit MIDI routes. The confirmed
portable-map console includes workspaces, read-only monitoring and direct maps.
The [MAM launcher](../../MAM_LATEST.command) selects that working revision.
The current console requires a selected CoreMIDI source (physical
or supplied by another app) and has no MIDI output or on-screen note source.
Documentation and UI work precede the next audible feature change;
they do not replace the musical milestones or bring RPC forward.

## Musical milestones

| Order | Work | Done when |
| --- | --- | --- |
| 1 — current | Acid + Poly | Preserve the default live acid sound; offer an eight-voice keyboard synth, waveform/envelope/timbre controls and portable presets; prove note release, sustain and voice stealing before a separate listening review |
| 2 | Movement and effects | Two assignable LFOs, delay/reverb, wet/dry, MIDI learn and performance macros work through bounded live commands with smooth changes |
| 3 | Chip and percussion instruments | Playable chip voices and a drum rack have explicit keyboard gates, per-part level/pan/mute/solo and supported live configurations |
| 4 | Grooves and patterns | Step sequencing, arpeggiation, swing, accents, per-step parameters and pattern switching share integrated frame timing and explicit boundary rules |
| 5 | Performance and production | Layers/splits, full session saving, performance recording, offline WAV jobs and comparison/progress have reproducible state and duration rules |
| 6 | Extensibility | A supervised gRPC candidate establishes typed Swift/C++ control; isolated plugin hosting follows with crash/hang fixtures |

The first Acid + Poly implementation passes its software checks. It adds one new
live instrument, not a general live rack host. Existing graph chip, percussion,
effects and modulation code is useful groundwork; its presence does not make
those features playable or editable in the console. A reproduced stale-telemetry
rollback was corrected with explicit command receipts. Recent-output capture
and separate Console/Core identities make discrepancies inspectable. The
maintainer confirmed basic operation of `7a9571e`, then requested a live waveform
and twenty-band spectrum. These read-only displays support the current musical
work; they do not add an audio equalizer or establish complete Poly/recovery
coverage. Movement and effects remain the next audible feature milestone.

On 27 November the maintainer also confirmed that the current console following
the Auto-waveform and build-label repairs works (`be82b2720d9a` runtime baseline).
This closes the outstanding broad workflow/display confirmation. Detailed Poly,
controller and recovery checks below remain separate; the response did not
enumerate those cases. See [current pickup](../HANDOVER.md).

## Supporting engineering work

Reliability remains P0 alongside musical development. Complete the relevant
prerequisite within each milestone rather than making all infrastructure a
gate before the next audible improvement.

| Priority | Work | Done when |
| --- | --- | --- |
| P0 | Extend realtime coverage and live-device verification | Exercise every supported node/configuration, C allocators, waits and deadline behavior; validate CoreAudio negotiation and fault recovery on hardware |
| P1 | Native macOS console and reusable live-session lifecycle | SwiftUI uses an owned session controller shared with the CLI; repeated start/stop, startup cancellation, panic, device loss and quit have explicit outcomes |
| P2 | Supervised engine process and typed control transport | A gRPC candidate proves Swift/C++ calls, bounded telemetry, version negotiation, stale-session rejection and disconnect shutdown; core builds remain offline |
| P1 | Rational beat-to-frame timing | Long-duration tempo/swing cases have explicit frame-error bounds; fractional rates no longer accumulate truncation |
| P1 | Unify offline session duration planning | Loop counts, rack overrides, command lengths and tails share a declared frame policy; short/generated sessions prove exact planned end frames |
| P1 | Stable structured failure diagnostics | Categorize invalid input, task failure and cancellation consistently; report locations and declare safe retry boundaries |
| P1 | Apply graph validation consistently offline | Prepared realtime graphs reject cycles/unknown links; replace the remaining offline insertion-order fallback with an explicit policy |
| P1 | Repair manual session crossfader automation | Activate valid targets in a separate behavior patch with event/DSP comparisons; preserve the established LFO path |
| P2 | Correct legacy clap noise bias | Compare the existing approximately [-1,0) mapping with bipolar/DC-corrected output in a separate sound migration |
| P2 | One parameter/schema authority | Generated docs and validation share units, IDs, ranges and migration rules |
| P2 | Portable offline core | CoreAudio separated from file/DSP libraries; Linux CI exercises actual offline rendering before claiming support |
| P2 | Isolated plugin host | Fake plugin fixtures cover crash, hang, late response and architecture mismatch outside the audio callback |

## Completed since 0.1.0

Rational timing has a [tested math boundary](../architecture/TIMING.md) in preparation. It is
not yet used by transport or playback; the P1 timing item remains open.
[C++ implementation extraction](../architecture/CPP-BOUNDARIES.md) proceeds separately from
sound/timing changes, with explicit target dependencies and local validation.

- Added live L/R waveform envelopes and twenty logarithmic frequency-energy
  bands, reading bounded recent output away from the audio callback. Explicit
  waveform zoom affects drawing only. Hold freezes the display; new sessions
  clear it. This is visual analysis, with
  generated-signal checks and separate manual verification, not live EQ processing.
- Repaired stale GUI control rollback with numbered renderer receipts and added
  exact recent-output WAV/JSON export plus independent Console/Core identities.
  The maintainer subsequently confirmed basic console operation at `7a9571e`.
- Added Acid + Poly with twelve native parameter definitions, a fixed
  eight-voice synth, richer Acid controls, five factory sounds and versioned
  presets with v1 migration. At the `0d99d39` checkpoint, all 317 native cases
  passed in default/debug/ASan/UBSan/TSan; all 34 Swift cases passed. Eighteen
  generated Acid comparisons
  preserve 4,062,960 stereo frames exactly against the preceding version.
  Instrument selection and a Poly factory preset were checked in an idle UI
  copy. The subsequent control report led to the receipt repair and basic
  operation confirmation above; comprehensive new-instrument coverage remains open.
- Added the first [SwiftUI console](../MACOS-CONSOLE.md) and a reusable live-session
  controller shared with the CLI. Explicit lifecycle, independent parameter
  commands, bounded Panic, sample-peak meters, stable device identity and
  validated portable presets have generated tests. Initial preset values are
  admitted before activation. The console uses a replaceable in-process
  adapter; broader device recovery checks and supervised RPC transport remain open.
- Corrected CoreMIDI lifetime for the long-lived console: discovery, monitoring
  and live sessions retain one shared successful client until process exit.
  Failed discovery invalidates stale UI inventory and shows service diagnostics.
  Repeated refresh and a running UR22C session with incoming notes were observed;
  this does not complete broader device recovery or listening acceptance.
- Added read-only hardware discovery and a timed MIDI 1 input monitor, with
  explicit source IDs, bounded buffering and loss/discontinuity reporting.
  Generated decoder/concurrency/CLI tests do not establish physical-device
  operation. [Hardware diagnostics](../HARDWARE-DIAGNOSTICS.md) provides the input
  check before the separate [live MIDI acid mode](../LIVE-MIDI.md).
- Added an explicitly routed monophonic live acid voice with key release,
  sustain, pitch bend, bounded block-boundary input and fail-stop on loss.
  Its HAL output uses the current hardware rate; client/hardware/buffer reports,
  callback compute timing and a wall-clock watchdog are separate from driver
  latency measurements. Existing graph/session routes remain unchanged.
  A UR22C / Xboard25 session at a09ea4f confirmed basic audible playing and
  release; the listener confirmed disappearance of a reported background tone.
  This is limited device evidence. Timestamp-to-frame mapping and reconnect
  recovery remain open; the P0 hardware verification item is not complete.
- Added explicit configurable cutoff/resonance/filter-envelope CC routing,
  with unchanged defaults, protected sustain/panic controls and invalid-map
  rejection before device activation. Generated checks cover routing and PCM
  compatibility; the new mapping requires a separate physical control check.
- Corrected CLI session export to retain mono/stereo channel layout and report
  the actual frame count. Unsupported parsed session/bus channel counts fail
  before graph loading. This closes the export-layout part of the planning
  item; duration planning and strict input validation remain open.
- Extracted CLI parsing, realtime session orchestration and pure rack planning
  into explicit targets, preserving offline output and existing CLI behavior.
- Moved node construction and offline session assembly into compiled
  `mam_nodes` and `mam_session_runtime` targets. Public headers retain their
  declarations/value types; isolated consumers verify implementation link
  dependencies. The extraction preserves existing sound and timing behavior.
- Moved ordinary Graph and prepared-graph implementation into `Graph.cpp` in
  `mam_core`, retaining the small header accessors. A Graph-first consumer links
  only its owning library and verifies prepared move construction/assignment
  and ID lifetime. Routing/summation/timing and legacy topology policy remain
  unchanged; Graph's structural extraction does not close the validation item.
- Corrected offline session repetition in a separate behavior patch: complete
  interleaved frames are concatenated without overlap and remainder frames are
  retained. Output-size guards precede allocation; the existing reset, hard-tail
  and last-segment meter policy is explicit. See [offline sessions](../architecture/OFFLINE-SESSIONS.md)
  for intentional output changes and the remaining planner/export limitations.
- Bounded multi-rack session startup/refill with one owned cursor, explicit
  initial-window rejection, ordered retries and reported late-event recovery.
  Capacity boundaries, different loop periods, one-shots, cancellation and
  dispatch are covered without an audio device. This completes the session
  portion of the startup milestone. See [refactoring evidence](REFACTORING.md).
- Migrated the remaining single-graph feeder, with finite cursors, initial
  admission before playback and no lost distinct events or zero-step loops.
- Prepared graph/session routing and buffers off-callback, bounded snapshot
  draining, and moved diagnostics/metrics to control-thread polling. A dedicated
  device-free harness measures first/variable blocks, C++ allocation, output and
  telemetry saturation. See [prepared realtime scope](../architecture/PREPARED-REALTIME.md).
- Bounded offline worker admission, futures for completion/failure, explicit
  drain/cancel-pending shutdown and joined ownership. Parallel render failures
  settle sibling tasks before releasing inputs; retries rebuild render state.
  See [worker lifecycle](../architecture/OFFLINE-WORKERS.md).
- Node-owned native noise, stable per-node seed derivation and graph/session
  seed propagation. Invalid seed values fail explicitly; reset and scheduler
  comparisons use generated noisy fixtures. See [seed migration](../architecture/RANDOMNESS.md)
  for intentional chip/seeded-clap changes and preserved unseeded clap behavior.

The prepared paths do not establish universal realtime safety or a hardware
deadline guarantee. Keep timing and manual crossfader changes separate so
their audio differences remain reviewable. Worker cancellation does not interrupt
running code or guarantee a shutdown deadline; broader node/device coverage and
structured diagnostics remain open.

The earlier session extraction preserved the then-existing loop placement
defects; the subsequent correction is a separate sound migration. Duration and
loop-count planning still use legacy arithmetic. Those issues remain separate
from corrected frame placement/export layout and the unintegrated rational-clock API.

## Next implementation sequence

The selected product direction is a native SwiftUI musical console over the
C++20 engine. The device/lifecycle console and **Acid + Poly** are implemented,
with richer sound controls, presets, recent-output capture and live visual
analysis. The live parameter subset has shared native metadata; this does not
close the wider graph-schema or realtime coverage items.

1. Review the [MIDI Learn capture and conflict workflow](MIDI-LEARN.md) with a controller.
   Continue the detailed keyboard and Inspector checks.
   The standalone build, view extraction and read-only monitor are implemented.
   Compare notes, sustain, stolen voices and CC values with a physical controller. The
   detailed plan defines independent implementation and acceptance steps.
   Alongside this work, continue chord, repeated-note, release, sustain,
   ninth-note and repeated-session coverage; the broad current confirmation
   does not substitute for evidence of those individual cases.
2. Add movement and space in a focused pass: supported LFO destinations and
   live effects with smooth controls. Review the existing DSP quality and
   callback behavior before exposing graph effects in the console. Share native
   parameter metadata with versioned maps/Learn. Internal virtual notes and
   external MIDI routes have separate ownership/loopback acceptance gates;
   neither requires gRPC or blocks an independently reviewable LFO addition.
3. Extend the instrument palette with playable chip voices and percussion;
   validate note-off behavior instead of connecting trigger-only nodes directly.
4. Integrate rational timing before groove sequencing and pattern transitions.
   Complete unified duration planning before session rendering/arrangement.
5. Add layers, session state and recording/export with clear capture and file
   ownership. A sound preset is not a saved performance or full project.
6. Add the supervised engine through the replaceable backend interface. Prefer
   a gRPC Swift/C++ proof before selecting runtime dependencies; compare
   Cap'n Proto if its capability model warrants the Swift binding work.

[Console architecture](../architecture/CONSOLE-ARCHITECTURE.md) records the transport direction
and acceptance gates. The app still uses an in-process native adapter. RPC,
dependency provisioning, supervision and plugin isolation remain separately
testable milestones; they do not block the first musical upgrade.

Hardware verification starts with discovery/input monitoring, then the explicitly
routed live acid command. Basic key-to-sound operation, release and reported
format/callback telemetry have been observed in one UR22C session. Next check
Poly chords/release/sustain, the explicit CC routes, repeated sessions and
stopping during startup. Timestamp-to-frame input and recovery need separate
work; a successful capture does not
establish end-to-end latency or every controller function.
Legacy graph/session output selection remains separate. This hardware work can
proceed ahead of the offline planning sequence below.

1. Define and test one offline duration plan covering rack overrides, commands,
   offsets, loop counts and tails. Keep the intended audible differences explicit.
2. Integrate the rational clock across event generation and all dependent bar,
   loop and end calculations. Include negotiated device rates before making a
   live timing claim; do not migrate only one rounding site.
3. Reject invalid offline graph topology consistently, with actionable errors.
   Then repair manual crossfader automation in its own behavior patch.
4. Continue mechanical realtime renderer implementation extraction separately,
   following [C++ boundaries](../architecture/CPP-BOUNDARIES.md). Keep templates and deliberately
   small inline primitives in headers; preserve PCM in extraction commits.
   The compiled Graph boundary is complete; device-adapter isolation remains.

Realtime hardware verification remains P0 alongside this software sequence;
it requires a device session and cannot be replaced by offline regressions.
Hosted CI also remains a release gate: runner-capacity cancellation is not a
test result. Validate the published revision, then review integration into main
and required checks as separate maintainer actions. See [CI recovery](../CI.md).

## Useful first contributions

- Improve one DigitalMania recipe with a clear parameter explanation and a
  generated-fixture test; preserve attribution and sample-free provenance.
- Add malformed WAV/job cases or a small diagnostic improvement.
- Verify the getting-started steps on a second Mac and report exact versions.
- Make generated players more accessible without adding services or trackers.
- Turn one timing/queue finding into a deterministic regression before its fix.

## Community infrastructure proposals

1. Maintain a short issue backlog with labels for bug, docs, DSP, tests and
   good-first-issue. Each item needs scope, an owner only when volunteered,
   and a runnable acceptance check.
2. Enable required CI checks and protected main after the initial clean import.
   The workflows are supplied; repository settings still require maintainer setup.
3. Publish release source/checksums and optional generated demo audio separately
   from Git. Document the exact source revision and tool versions for each asset.
4. Add reviewers as contributors build experience. Publish decisions and
   compatibility notes; avoid assuming a larger maintainer team already exists.
5. Add fuzzing for file/JSON readers and scheduled dependency/license review.

The full DigitalMania production, reference recordings and personal archive are
outside this community repository. Musical acceptance and software correctness
remain separate judgments.
