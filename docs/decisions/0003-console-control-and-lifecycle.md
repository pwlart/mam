# 0003 — One native session owner and acknowledged controls

Decision dates: 26–27 November 2026. Recorded: 27 November 2026.
Status: implemented; on-screen notes, MIDI Learn and output routing are future work.
Source checkpoints: `a3faa96`, `a09ea4f`, `c1df47a`, `859acc5`, `d205939`,
`0d99d39`, `7a9571e`.

## Context and decision

Live keyboard playing exposed different requirements from sequencer-triggered
voices: explicit note release, sustain, duplicate-note handling and bounded
input loss policy. The CLI and SwiftUI console share an owned native session
controller; the Swift backend remains replaceable. The interface carries
values/commands, not shared mutable DSP objects.

One worker owns device preparation, activation and cleanup. Running means
activation succeeded; restart requires completed cleanup. Failed native cleanup
quarantines the process instead of freeing possibly live callback state.
CoreMIDI discovery and sessions retain one successful process-owned client;
individual ports and callback gates still have scoped ownership.

The live Acid gate preserves the default oscillator/filter behavior, with the
duplicate-note release correction explicit. Poly is a distinct eight-voice
instrument with its own keyboard envelopes and stealing policy. Instrument
replacement and preset loading are stopped-session operations.

Control request admission is not application. Each GUI request carries a
receipt through the native handoff; the renderer publishes the applied target
and consumed receipt together. Older status cannot overwrite a newer pending
request. Replaceable parameter values may coalesce; musical note events keep
their explicit ordering/loss policy. Mapped MIDI can override a GUI target at
the same block boundary. A receipt is not a measurement of instantaneous
smoothing or an audible verdict.

Native metadata owns parameter IDs, ranges and units. Portable v2 sound presets
retain channel/CC mappings and migrate v1 presets explicitly. Local endpoint
preferences remain separate, resolved against fresh inventory without silent
fallback. Any later split of mappings from sound presets needs a migration
adapter that preserves the old semantics.

## Alternatives and consequences

Disposing the final MIDI client after every scan caused a long-lived GUI failure;
short-lived CLI process behavior was insufficient evidence for that lifetime.
Treating every poll as authoritative caused reproduced parameter rollback;
command receipts distinguish old observations from applied new intent.

Do not solve UI reorganization by recreating a session when changing tabs.
Preserve one lifecycle/polling owner. A selected CoreMIDI source may already be
virtual if another application publishes it, but current MAM has no on-screen
note source or MIDI output. Multiple input origins require explicit note
ownership before interactive HUD controls can share a pitch safely.

gRPC is a later supervised transport candidate, with Cap'n Proto as a possible
comparison. No RPC runtime or audio streaming is implied by the replaceable
backend. Typed versioning, bounded telemetry and owner-loss policy precede that
change; neither RPC nor UI code belongs in the audio callback.

Canonical references: [live MIDI](../LIVE-MIDI.md),
[console architecture](../architecture/CONSOLE-ARCHITECTURE.md),
[console guide](../MACOS-CONSOLE.md) and [controller plan](../plans/STANDALONE-CONSOLE-MIDI.md).
