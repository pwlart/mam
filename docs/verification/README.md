# Verification records

This index separates software results, device observations and human acceptance.
Historical entries below were curated on 27 November 2026 from retained
development reports; they were not rerun by writing this document. They are
summaries, not a claim that private raw logs or captures are available publicly.
The [migration ledger](../DOCUMENTATION-MIGRATION.md) records their provenance.

For current commands, supported fixtures and known measurement limits, use
[TESTING](../TESTING.md). For current work, use [HANDOVER](../HANDOVER.md).

## Historical software checkpoints

| Date / source | Recorded result | Scope and limits |
| --- | --- | --- |
| 23 Nov · `b85f541` | 67 native cases in default/debug/ASan/UBSan/TSan; Python preset 68 CTest entries including 69 pytest cases; four generated PCM renders exact against the community baseline | CLI/session extraction and bounded scheduling; no device deadline claim |
| 26 Nov · `dd1b409` | 262 native cases in all five native configurations; Release/LTO build and saved-render comparisons | Compiled Graph boundary; no new routing/topology/timing semantics |
| 27 Nov · `0d99d39` | 317 native cases in all five configurations; generated Acid compatibility and Poly voice tests | New Poly behavior requires listening; default Acid preservation does not prove every controller/device case |
| 27 Nov · `7a9571e` | 354 native cases in all five configurations and 51 Swift cases; parameter impact, exact capture/PCM and receipt checks | Reproduced stale rollback repaired; historical physical cause not universally established |
| 27 Nov · `2a6d924` | 364 native cases in all five configurations and 59 Swift cases | Generated waveform/spectrum, concurrency and stale-state fixtures; no played-note GUI audition in that record |
| 27 Nov · `36f26b0` | 364 native Release/LTO cases and 61 optimized Swift cases | Dedicated local Release candidate; no notarization, distribution or Release hardware audition |
| 27 Nov · `d8deeb6` | 364 native default cases and 65 optimized Swift cases; captured-window before/after drawing | Auto visual scale repair; PCM and gain unchanged; capture was analyzed rather than auditioned |
| 27 Nov · `be82b27` | 65 Swift cases, clean Release build/signature and source checks | Build-label change; native suite was not rerun because native source was unchanged |

These counts describe those checkpoints, not a requirement that a future suite
keep the same count. A successful local build does not establish hosted CI for
that revision. The [CI guide](../CI.md) records runner-acquisition failures and
the distinction between ARM, Intel, local and hosted evidence.

## Historical device and human evidence

| Date / checkpoint | Observation or response | What remains separate |
| --- | --- | --- |
| 26 Nov · `a09ea4f` | UR22C/Xboard 25 basic audible operation and release; listener confirmed disappearance of the reported background tone | Factory knob mapping, full controls, latency and recovery |
| 26 Nov · `d205939` | Repeated GUI discovery and a running UR22C session with incoming notes after the CoreMIDI lifetime repair | Complete disconnect/reconnect, startup cancellation and repeated stop/quit coverage |
| 27 Nov · `5c59453` | A silent UR22C session showed Live mode and advancing captured audio | No played-note waveform in that observation |
| 27 Nov · `be82b27` runtime baseline | Maintainer confirmed that the current console works after the waveform/build-label fixes | Response did not enumerate Poly chords, ninth-note stealing, each CC or device recovery |

UR22C/Xboard 25 evidence is a tested setup, not a hardware requirement. Raw
endpoint IDs, inventories, performances and personal capture filenames remain
outside public source. The current audio path applies input at callback
boundaries; none of these results measures end-to-end latency.

## Standalone and workspace checks

The extraction at `e4faa90` built from an independent macOS checkout in a
path with spaces. Its default CTest suite passed 365 entries. The Swift suite
passed 28 value and 37 lifecycle cases. An optimized Release console built
and passed strict local signature verification. The native pulse example
rendered 540,225 stereo Float32 frames at 44.1 kHz.

A second fresh standalone checkout built clean **b8e69ace130b** on arm64 with
Apple Swift 6.4.2, Apple Clang 21.0.0, CMake 4.3.3 and Ninja 1.13.2.
Both compiled components identified as Release. The default suite passed
365 CTest entries, the Swift suite passed 28 value and 38 lifecycle cases,
and all nine repository-check fixtures passed. The native pulse matched the
extraction build across all 540,225 stereo frames.

Seven AppKit fixture images cover idle, running, held and failed states,
including reduced width, a docked Inspector and an accessibility text-size
environment. A mounted session continued polling across all three workspaces
while retaining Hold and capture availability. The fixture observed one start,
zero stops and zero parameter commands. Reproduce with the commands in
[Testing](../TESTING.md). Physical keyboard, focus and VoiceOver review remain
open. The candidate has received software verification only.

## Controller monitor, 27 November 2026

Release **17b99e892174** on `feat/console-midi-observer` passed local strict
signature verification on arm64 macOS. The bundled Swift and embedded native
identities both report a clean Release build of that revision, with native LTO.

- All **369 CTest entries** passed independently under default, debug, ASan,
  UBSan and TSan. Coverage includes control-reader concurrency, event eviction,
  unknown and zero CCs, note stealing, sustain, Acid priority and release.
- All **29 Swift value cases and 38 lifecycle cases** passed. An additional
  generated nine-note Poly sequence passed through the native renderer, bridge
  formatter and Swift snapshot decoder with eight voice pitches, a pedal-held
  note, centered bend, an observed zero CC and an unseen CC.
- **120 pairs of Float32 stereo renders** matched the previous workspace build
  **b8e69ace130b** byte for byte. The 18,432,000 frames cover Acid and Poly at
  44.1, 48 and 96 kHz with each supported parameter, using capture-disabled
  reference and changed-control sequences.
- Nine generated layouts cover wide and narrow banks, held notes, sustained
  notes, releases and session states. The mounted session retained capture and
  polling across navigation. Hardware comparison, keyboard focus and VoiceOver
  remain open. The [console guide](../MACOS-CONSOLE.md) gives the physical check.

## Portable controller maps, 27 November 2026

Release **b86c191065bc** on `feat/portable-controller-maps` passed strict
local signature and embedded identity checks. Core and Console report the
same clean revision. The change is confined to the console, tests and docs.

- All 369 default native CTest cases, 31 Swift value cases and 40 Swift
  lifecycle cases passed. Tests exercise the example file, failed writes,
  a 64 KiB import limit, duplicate and reserved CCs, running-session guards,
  the initial Start request and v1/v2 sound-preset precedence.
- Compiling the old and new Swift preset readers separately produced identical
  acceptance and serialized migration results for 5,460 generated preset
  inputs. Both accepted 3,510 and rejected 1,950. The cases vary channel,
  CC, route and preset version.
- Ten AppKit layouts rendered, including the map file actions. The mounted
  workspace navigation fixture passed. Physical mapping and VoiceOver await
  review. Native sanitizers and PCM parity were last run for the controller
  monitor; this pass changed no native renderer or bridge source.

## Standalone architecture, plans and launchers, 27 November 2026

The maintainer reported “it is working” for the portable-map Release
**b86c191065bc**. It became the first explicitly selected latest console.
Detailed device and VoiceOver scenarios were not enumerated in that report.

The organization change **c95badcdc2cf** was checked in an independent local
clone in a path containing spaces. It started without a build directory and
rebuilt the pinned console using only MAM’s history. The rebuilt bundle passed
strict local signature verification. Its Console and embedded native Core
both identified the same clean Release revision as the tested original.
Preparing a second time reused that bundle.

- All **369 default native tests** and **71 Swift tests** passed in the clone.
  The generated pulse matched the earlier PCM across 540,225 stereo frames.
- Missing, mismatched, dirty and damaged bundles were rejected. The stable
  launcher selected the expected bundle from an unrelated working directory
  and propagated Launch Services’ result with opening stubbed.
- All 19 relocated architecture and plan documents retained their sections,
  an indexed canonical path and a forwarding page. The current handover also
  moved into documentation.
- A second independent copy made with the checkout helper at **74b3d8f022cd**
  preserved all 30 local branch tips, the tag and hosting remote. It prepared
  the same clean Release without sharing the source Git object store. An
  occupied destination was refused and its sentinel file remained intact.

The refactor changed launcher and documentation ownership. The standalone
checks used generated material and did not start a physical audio or MIDI session.

## MIDI Learn review candidate, 28 November 2026

The local arm64 Release at **17ca28821d22** passed strict code-signature
verification. The Console resource and embedded Core build record both report
that clean revision. The [release catalog](../../launch/releases.json) names this
candidate `midi-learn`. The maintainer-tested `controller-maps` remains latest.

- The default configure and build completed. `ctest --preset default` passed
  all 369 entries. `bash tools/test_console.sh` passed 31 value and 45
  lifecycle cases with Apple Swift 6.4.2.
- Generated Learn fixtures exercised overlapping polls, channel and reserved
  CC filtering, capture order, lost input, timeout, cancel, replace, swap and
  undo. Stopping, restarting and changed selections were tested. The updated
  routes reached the next Start request and round-tripped in a map.
- Eleven generated workspace layouts rendered. The narrow Learn conflict view
  displayed both destinations, the Stop instruction and both action buttons.
  The mounted session navigation check passed.
- Device and listening acceptance is pending. Follow the
  [physical controller review](../plans/MIDI-LEARN.md).

## MIDI Learn System Reset, 28 November 2026

The arm64 Release **52d7417** is named `midi-learn-02`. The Console resource
and embedded Core both report this clean revision and the bundle passed strict
local signature verification. The physical knob and playback review is pending.

- A generated MIDI System Reset before the first eligible CC left Learn armed
  in **17ca288**. The new Swift regression failed on that implementation. The
  corrected capture scans events in arrival order. It ignores pre-arm history,
  cancels on a reset while waiting, and keeps a CC already captured before a reset.
- The default native configure/build and all 369 CTest entries passed. The
  console suite passed 31 value cases and 46 lifecycle cases. The AppKit layout
  fixture rendered eleven views and passed the mounted navigation check.

## Recording a new result

Each new verification report should include:

- Source revision and clean/modified status; independent Console/Core build
  identities for app checks; compiler, configuration and relevant architecture.
- Exact commands or fixture names, result counts/failures/skips, and declared
  scope. Name unrun checks instead of inheriting a prior pass silently.
- Compatibility evidence for a mechanical move, or the intended audible
  difference for a behavior change. Use generated, redistributable fixtures.
- Device actions and human feedback only when actually performed/received;
  distinguish observation, measurement and listening.
- Remaining limitations and next reproducible check. Keep publication status
  separate from software or musical acceptance.

Store small portable summaries here. Raw build outputs, generated audio and
private captures stay in ignored local storage or explicitly managed CI
artifacts. Do not create links that require a parent checkout. Refer to source
commits and public contracts rather than copying raw historical audit trees.
