# Changelog

## Unreleased

- Add a stable latest-console launcher with named, revision-checked local builds.
  Group architecture, plans and current handover under the documentation index.

- Save and load the MIDI channel and three direct CC assignments as a portable
  controller map. Existing v1 and v2 sound presets restore their original routes.

- Show held and pedal-sustained notes, release-stage voice pitches, observed CC
  banks, pitch bend and the latest sixteen received events in the console.
- Add Play, Sound and MIDI workspaces with a persistent session bar, signal
  dock, capture export and separate Console/Core identities. The responsive
  Inspector shows control receipts, metrics and build details on demand.

- Own portable build/open/hardware/play launchers within MAM. The safe console
  wrapper creates fresh candidates and opens only an explicitly selected app.
- Curate engineering decisions, verification history, design principles and a
  complete documentation migration ledger. Reject Markdown links escaping the
  repository, with generated regression coverage in repository CI.
- Add a standalone current handover and staged repository/UI/MIDI plan; curate
  portable knowledge while retaining private production evidence separately.
  Mapping/Learn and virtual MIDI output remain on the roadmap.
- Show independent Console/Core version, build type, commit and optional tag;
  provide a dedicated optimized Release console build with checked native LTO.
- Add live L/R waveform and twenty-band spectrum analysis outside the audio
  callback. Make Live/Hold explicit and quiet signals readable through bounded,
  labelled Auto visual zoom; audio gain and captured samples are unchanged.
- Repair stale GUI parameter rollback with renderer receipts. Add exact rolling
  ten-second Float32 WAV/JSON output capture, frozen before the save dialog.
- Add Acid + eight-voice Poly, twelve live parameters, factory sounds and v2
  portable presets with v1 migration. Preserve the default Acid sound; Poly
  introduces new envelope, sustain and voice-stealing behavior.
- Add the SwiftUI console and shared owned live-session lifecycle; retain one
  process-owned CoreMIDI client across discovery and sessions. Device failures
  invalidate stale selections rather than silently choosing another output.
- Add read-only hardware discovery, bounded MIDI monitoring and explicitly
  routed live acid playback with release/sustain/pitch and configurable CCs.
  Correct duplicate-note release and gate the live voice explicitly.
- Preserve offline session export channel layout/frame counts and correct loop
  placement/remainder frames. Duration planning remains a separate open issue.
- Extract TransportGenerator, node construction, session assembly and Graph
  implementations into owning compiled targets. Add rational clock mathematics
  as a tested foundation; it is not yet integrated into transport/playback.
- Bound hosted CI concurrency and retain diagnostics with explicit runner
  architecture choices. A runner allocation cancellation is not a test pass.
- Give native chip/clap instruments owned random streams and stable per-node
  seed derivation. Apply CLI/JSON seeds consistently to graphs and session racks;
  validate the full uint32 range. Chip noise and explicitly seeded clap output
  intentionally change; unseeded clap and noise-free synthesis remain compatible.
- Bound offline worker admission, with explicit full/closed errors, task futures,
  drain or cancel-pending shutdown and serialized joining. Propagate node failures
  only after all accepted siblings settle; discard partial output and rebuild
  render state on retry, including channel changes.
- Add prepared graph/session callback paths with preallocated routing and DSP
  buffers, bounded command draining and numeric telemetry polled off-thread.
  Query actual device slice capacity, silence/report unsupported blocks and
  stop CLI playback after a callback fault. Device-free callback tests detect
  C++ allocations and console output, including the first block after setup.
- Preserve legacy session ducker resets and inactive manual xfader commands;
  reject nonfinite configuration and bound phase wrapping. Prepared graph
  validation rejects cycles and unknown connections; offline policy is unchanged.
- Migrate single-graph playback to the owned event cursor. Prime before audio
  activation, bound finite explicit schedules, retain distinct events and late
  groups, and join the feeder before reading final statistics or releasing inputs.
- Extract CLI parsing and realtime session application code into `mam_app`;
  extract device-independent rack timelines into `mam_session`.
- Remove the unreachable duplicate realtime session branch. Preserve existing
  CLI behavior, transport rounding and offline audio, with characterization tests.
- Use one owned, bounded event cursor for multi-rack session startup and refill.
  Reject an overfull initial window before activation, prevent repeated loops
  and out-of-order one-shots, retain events on queue pressure and report lateness.
- Preserve timestamp-group order during late recovery, join the producer before
  releasing its inputs, reset the clock before activation and stop audio before
  closing metrics. Broader node/device and clock/RNG verification remains open.

## 0.1.0 — 2026-11-21

First community snapshot of the existing C++20 engine and optional Python tools.

- Standalone source tree without generated builds, audio or installer bundles.
- MIT license for original code and recipes; retained third-party notices.
- Synthesized DigitalMania examples with source provenance and native mixing.
- Contributor, governance, security, testing and release documentation.
- Vendored nlohmann/json and doctest with offline integrity checks.
- Repository-local Python setup without a parent-workspace dependency.
- Existing graph/stem/Python contracts retained; realtime, random-state and
  strict-schema limitations remain documented.

Earlier development history is preserved separately by the maintainer.
This public repository starts from this reviewed snapshot.
