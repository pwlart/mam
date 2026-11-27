# Standalone MAM, performance console and MIDI surface

27 November 2026 · Planning baseline: `be82b2720d9a` · Community preview 0.1.0.

The maintainer confirmed that the current console works and requested a plan
for repository independence, more useful screen space and an Xboard-inspired
interface for receiving and generating MIDI. This document records the implementation sequence at that baseline. The workspace
layout and read-only controller display now have local review candidates.
[Current status](../HANDOVER.md) covers verification and pending hardware review.

For current locations, use the [repository structure](REPOSITORY-STRUCTURE.md) and [plans index](README.md). Below is the staged plan at its original baseline.

## Direction and ownership

MAM should be usable, buildable and maintainable from its own checkout. The
music project is a consumer of MAM; it must not be MAM's documentation server,
configuration source or build prerequisite. Keep two independent repositories.
Do not combine histories, reset history again or move production media into MAM.

The product is a programmable instrument and performance workspace. Use the
existing C++20 engine, SwiftUI frontend and replaceable backend. Improve this
boundary incrementally; a folder cleanup is not a reason to replace the engine
or introduce RPC. Movement and effects remain the next audible milestone.

| Owner | Canonical content |
| --- | --- |
| MAM | Build/use instructions, contributor and agent rules, engine contracts, UI design, MIDI profiles/routing, public examples, tests, roadmap and portable verification |
| Production project | Masters/stems, reference recordings, source permissions, artistic decisions, personal tribute, listening approvals for production, raw hardware/capture records and old private audits |
| Production integration | Exact MAM source/binary identity used for a render, adapter commands and production parity evidence; this stays with the production |
| Local user state | Device identities, learned personal mappings, window state, captures and logs; separate from portable sounds and public source |

## Documentation migration

The inventory found 27 MAM audit Markdown files in the parent and 30 public
Markdown guides in MAM's documentation directory. Existing MAM guide links do
not escape the repository. Most reusable contracts are already here. The gaps
are current pickup, decision rationale, recent changelog entries and a public
verification index. Import the missing knowledge, not duplicate policy trees.

First add only `docs/plans/`, `docs/decisions/` and `docs/verification/` as needed.
Keep existing guide paths during this pass. Root `README.md` is the entrance,
`AGENTS.md` the durable agent policy, `HANDOVER.md` the short current pickup,
`CHANGELOG.md` user-facing changes and `docs/plans/ROADMAP.md` the prioritized backlog.
Neither handover nor roadmap should become a second chronological audit log.

The table names parent sources for migration traceability only; they are not
runtime dependencies or links that a contributor must follow.

| Parent material | MAM canonical destination and action |
| --- | --- |
| MAM rules in parent AGENTS; working agreement | MAM AGENTS and CONTRIBUTING: carry scoped autonomy, technical/listening/release distinctions and compatibility rules; exclude production locks |
| Current parent HANDOVER and native-tools registry | MAM HANDOVER: source baseline, capabilities, acceptance limits, next task and repository-relative commands; parent retains production dependency identity |
| MAM decisions D035–D059 | New short, topic-based records in `docs/decisions/`: ownership/lifecycle, command receipts, capture/visualization, compatibility and transport priorities. Record original context/date, separate implemented decisions from proposals; do not adopt the private numbering as public authority |
| C++20, Python bridge and nodeFlow lessons | Existing GETTING-STARTED, TESTING, Python README, NATIVE-STEMS, ENGINE-CONTRACT and NODEFLOW-ADOPTION; fill demonstrated omissions only |
| Refactor, realtime, workers, randomness, timing, assembly and Graph audits | Existing REFACTORING, PREPARED-REALTIME, OFFLINE-WORKERS, RANDOMNESS, TIMING and CPP-BOUNDARIES remain contract owners; add a concise verification index |
| Session loop and export audits | OFFLINE-SESSIONS and CHANGELOG: preserve intentional audio differences and unresolved duration-planning limits |
| CI audit | CI guide: keep runner allocation, actual execution and architecture-specific results distinct |
| Hardware, live MIDI and CC-routing audits | HARDWARE-DIAGNOSTICS and LIVE-MIDI; sanitized hardware matrix with tested scope, no endpoint IDs or full inventories |
| Console, CoreMIDI, Acid/Poly, controls/capture audits | MACOS-CONSOLE and CONSOLE-ARCHITECTURE plus decision records; preserve lifecycle, parameter receipt and preset migration contracts |
| Visualization, Live/Hold, waveform scale, build-label and Release audits | Existing console guide plus verification summary and current acceptance; private PCM and screenshots remain private |
| Visual reference | MAM-owned design guide: observed tokens, hierarchy and accessibility; no website or parent dependency at runtime |
| Parent Finder launchers | MAM-owned launcher entry points delegating to existing tools; parent wrappers become thin delegates after validation |
| Security investigation, history restart and production crossover audits | Retain parent originals. SECURITY, RELEASING, NOROCKSTAR and example provenance contain the public lessons; do not import secret-scan findings or private media identities |
| Production plans, rights, sources and personal memories | Remain in the production repository; no public migration |

For every migrated subject record source, disposition, canonical target and
verification. Keep original private audit evidence unchanged. A public evidence
record should state source revision, command/configuration, result and limits;
do not replace missing evidence with a claim that a historical test ran today.
Raw logs and captures stay ignored. Repository checks should reject relative
Markdown links that resolve outside the checkout, not merely missing files.

After ownership is settled, a separate documentation-only change may group
guides under `docs/guides/`, contracts under `docs/architecture/`, and schemas,
parameter tables and marked legacy sketches under `docs/reference/`. Keep
short compatibility link pages at previous published guide paths. Move schema
paths only with consumers and tests. Do not create empty folder hierarchies now.

## Source and build structure

Keep `src/`, `apps/macos/`, `python/`, `tests/`, `examples/`, `tools/`, `cmake/`
and `vendor/`. Their existing target boundaries are more valuable than a large
rename. Continue the [C++ boundary policy](../architecture/CPP-BOUNDARIES.md): compiled
ordinary implementations, header-visible templates and small primitives,
mechanical moves separate from timing or sound changes.

In the app, first extract session bar, sound editor, controller view, signal
dock, connections and diagnostics from the root view. Separate file-panel and
preset orchestration from drawing. Keep one session owner and one stable polling
lifecycle outside workspace tabs: changing tabs must not stop or duplicate
polls, recreate the engine or clear captures. Split the model into coordinators
only where ownership is clear. If files later move into feature subdirectories,
update the build script's current top-level Swift glob and test source lists in
the same change. Do not leave source silently excluded from the app.

MIDI parsing/profiles/routing should be device-independent; CoreMIDI endpoint
creation and sending belong to platform adapters. Reuse the current
`src/hardware/` decoder/inbox and `src/live/` boundary rather than duplicating
them in Swift. New routing deserves an explicit owning target when implemented.

MAM should own build, open-existing, input-check and play launchers, with separate
actions. Opening an app must not start audio or transmit MIDI. New review builds
use distinct output directories; never replace the running app. Keep the current
working bundle available until its replacement is accepted. No extra registry
of hard-coded historical build paths: derive build identity from the artifact.

## Screen hierarchy

The present root scroll view contains setup, transport, every instrument control,
analysis and diagnostics. Its fixed 306-point setup column consumes space after
connection, while transport and faults can scroll away. Replace that arrangement
with a persistent frame around one focused workspace.

| Region | Always visible | On demand |
| --- | --- | --- |
| Session bar | Start/Stop, Panic, actual session state, selected sound and modified marker, output gain, L/R peaks, MIDI activity, short connection summary | Device selectors, refresh, channel/input-mode details |
| Workspace: Play / Sound / MIDI | Selected workspace and its useful controls; Play is default | Sound opens complete instrument editing; MIDI opens profile/mapping/monitor work |
| Signal dock | Compact waveform and 20-band spectrum, explicit Live/Hold, Auto scale indicator, capture availability/export | Enlarged analyzer, fixed-scale choices, exact audio position/range and capture details |
| Status/build strip | Actionable fault, separate Console/Core version, build type and short revision; tag/modified state when present | Copyable full identity, compiler/configuration and diagnostic report |
| Context inspector | Selected control's label/value when opened | Units/range, mapping, pending/applied receipts, raw endpoint IDs and bounded event log |

On Play, show the most useful instrument controls and the compact keyboard or
controller surface. Sound holds deeper envelope/timbre editing. MIDI holds Learn,
routes and event inspection. These are views of the same session, not separate
instruments. Preserve the present stopped-only instrument/preset change rule;
explain disabled actions instead of introducing untested hot replacement.

Keep both waveform and spectrum available in the normal layout. The spectrum
is analysis, not an audible equalizer. Auto zoom affects only drawing; display
that fact without filling the screen with diagnostic prose. Preserve Live on
Start, Hold semantics, stale-session rejection and the ten-second export that
freezes before the save dialog. Requested versus applied parameter state must
survive the layout change.

Target the existing 980×820 window first: no outer horizontal scrolling and
transport/Panic/faults always visible. The inspector overlays or replaces a
workspace detail at this width; it docks beside the workspace when there is room.
At larger text sizes, let workspace sections scroll independently while the
session frame remains accessible. Use tooltips for explanation, never as the
only place to find a control name, error, MIDI-send state or value. Provide focus
order, keyboard adjustment, VoiceOver labels/values and non-colour status cues.
Keyboard-note shortcuts must not fire while editing text.

Preserve the dark surface, cyan signal accents, magenta actions and monospaced
technical labels. Reduce the oversized masthead and repeated numbered cards.
The pwl.art token reference was observed on 20 November; the live site could
not be retrieved on 27 November, so this is a continuation of the existing
design vocabulary, not a newly verified brand specification. A later design
guide must include actual contrast/focus/reduced-motion checks, not just colours.

## Controller HUD: observe, map, then play

Use an original MAM surface inspired by the Xboard 25: a 25-key viewport,
two rows of eight control positions, pitch/modulation and octave context.
Its manufacturer manual confirms assignable knob messages/channels; never
assume the physical knob-to-CC assignments. Learn or configure them. The manual's
Data Entry/Master Volume slider uses SysEx in play mode; it is not an assumed
CC7 input. Link the manual rather than bundling its artwork or editor software.

The surface is a generic, versioned profile, with Xboard 25 as the first example.
Other keyboards and compact layouts can reuse it. In a narrow view, show eight
controls with explicit bank selection; the full MIDI workspace shows all sixteen.
Unassigned and unsupported controls stay labelled. Do not invent working LFO,
aftertouch, macro or effect destinations before their engine support exists.

| Layer | Responsibility |
| --- | --- |
| Layout profile | Portable stable control IDs, positions, labels, control kinds and viewport; no machine IDs, DSP ranges or sound values |
| Mapping | Source route, MIDI channel/message, stable native parameter ID, scaling, polarity and takeover policy; versioned separately from sound presets |
| Local connection preferences | Endpoint identity, device selection and enabled routes; never exported as a portable preset by accident |
| Runtime state | Observed controller values, source-owned notes/sustain, requested/applied targets, pending commands and direction of activity |

**Observe first.** The current snapshot's single active note cannot describe
Poly chords. Add bounded snapshots for held and sustained notes, velocity,
bend and observed CC state. Show input notes separately from sounding/releasing
voices: a held note may have lost a voice through stealing. Unknown controller
positions stay unknown until observed. Observation must not consume the live
inbox a second time. A small bounded event monitor reports its own dropped
display events without losing musical events or blocking audio.

The [version 1 controller map](../CONTROLLER-MAPS.md) implements portable direct assignments and the legacy sound-preset adapter.

**Map next.** MIDI Learn is explicit: select a target, arm, move one control,
review conflicts and commit/cancel. Include timeout and an undo path. Default
continuous knobs to pickup/soft takeover when preset or GUI values differ;
show the observed and target positions until they meet. Preserve the current
legacy direct-CC behavior for existing profiles/presets; adopting pickup is an
explicit mapping change. Reserve sustain and channel-mode safety messages.
Reject unsupported message types and duplicate routes unless an explicit macro
policy supports them. Native parameter metadata remains the range authority.
Initially apply mapping replacements while stopped. Applying a learned map
during playback requires a separately tested, bounded map-swap contract.

Do not silently change v2 sound-preset semantics, which currently include channel
and the three CC mappings. Define a migration adapter before separating those
fields into controller maps. Loading old sounds must still produce their old
valid configuration, and importing a map must not open devices or emit messages.

**Play/send last.** Add internal virtual notes independently of external MIDI
output. Current Start requires a selected CoreMIDI source, which can already be
virtual if published by another app; it has no on-screen-only input mode.
Introduce explicit MIDI Source, On-screen and Combined input modes. An output device remains necessary to hear
MAM, but an external keyboard need not be. A later controller-only mode may send
MIDI without starting audio and must have its own explicit active state.

## MIDI routing and realtime constraints

The existing DIN route is keyboard OUT to interface IN. No MIDI cable back to
the keyboard is required for receiving it, and this plan does not promise
physical knob feedback. On-screen controls can instead address MAM or another
software instrument through a deliberately enabled route.

Name virtual endpoints from the user's perspective: **MAM MIDI In** receives
from other apps (CoreMIDI destination); **MAM MIDI Out** publishes to other apps
(CoreMIDI source). A separately selected external destination uses an output
port. Start with MIDI 1 note, CC, sustain and pitch semantics. Pressure can be
displayed before it is a sound destination. Defer SysEx, firmware/editor parity,
NRPN/RPN, MPE and MIDI 2 features until their own contracts and tests exist.

The proposed routing boundary must satisfy these rules before sending:

- UI, hardware and virtual-port producers have bounded admission and a single
  defined ordering/merge policy. Do not add concurrent writers to a queue whose
  contract does not permit them. No Swift objects, JSON, device calls or RPC in
  the audio callback. Existing physical input remains block-boundary scheduled;
  do not claim sample-accurate input from retained host timestamps alone.
- Notes carry source ownership plus channel/pitch. Releasing an on-screen key
  must not release the same note held by hardware. Define duplicate note-on,
  sustain, velocity and voice-stealing policy with generated examples before
  implementation. Preserve existing single-source Acid behavior.
- UI focus loss releases only UI-owned gestures. Stop/Panic/source disconnect
  handles owned notes and sustain explicitly. A lost destination disables its
  route and reports that delivery cannot be guaranteed; do not replay held
  notes automatically on reconnect. Panic affects MAM and explicitly armed
  destinations, never every endpoint on the system.
- Receiving/painting feedback never causes a send. MIDI thru is off by default.
  Reject self-routes and cycles known to MAM; internal origin IDs are not carried
  through arbitrary external MIDI applications. Bound send rates and queues,
  stop an unsafe route visibly and test an actual loopback peer. Do not claim
  perfect external loop detection from short-term message deduplication.
- Keep note-off/sustain-release delivery from being starved by replaceable
  controller values. Musical queue overflow is an explicit fault/release policy,
  not silent loss. Reuse process-owned CoreMIDI lifetime with owned ports and
  callback gates; disconnect/quiesce before disposing routing state.
- Version routing/profile contracts independently from UI and sound presets.
  Keep export voluntary and sanitized; the diagnostic event log is not an
  unlimited performance recorder.

## Delivery sequence and acceptance

Each step is independently reviewable. Do not hide behavior changes inside a
source move. New sound and new MIDI routing are tested separately from layout.

| Step | Deliverable | Completion evidence |
| --- | --- | --- |
| 0 — this planning pass | MAM handover, current roadmap/changelog and this ownership/UI/MIDI plan | Documentation/link/hygiene checks; current user confirmation recorded with its actual scope |
| 1 — standalone maintenance | Curated decision/verification index, complete migration ledger, portable launchers, parent reduced to integration pointers | Fresh checkout outside parent, including a path with spaces: native build/tests, Swift tests/build, generated example; no parent link/import; source archive identity stays honest |
| 2 — console structure and layout | Extract views with unchanged behavior, then persistent session frame, Play/Sound/MIDI workspaces and inspector | Existing model tests; screenshots at normal/narrow/large-text sizes in idle/running/failed/Hold states; every control and export remains reachable; maintainer checks keyboard workflow |
| 3 — observe the controller | Accurate note/CC snapshots and read-only generic/Xboard HUD | Chord, sustain, voice-steal, silent/unknown state and saturation fixtures; no audio changes; hardware notes/knobs agree with displayed input |
| 4 — maps and musical movement | Versioned mappings, Learn/pickup and macro groundwork; focused two-LFO/effects implementation as separate changes | Schema migration/conflict/cancel tests; smooth bounded controls; sound comparisons for each audible addition; hardware mapping check |
| 5 — virtual performance | Internal on-screen notes, then explicit virtual ports and optional external destination routes | Same-pitch multi-source ownership, release/focus loss, loopback, bounded flood, source/destination loss, repeated start/stop and no automatic output on launch |
| 6 — next musical scope | Chip/percussion, rational-clock-backed grooves, then layers/session/recording/export | Existing roadmap timing/duration and listening gates; no implicit promotion of a capture into a saved project |
| Later — process boundary | Supervised typed transport, gRPC proof first; compare Cap'n Proto if warranted | Version negotiation, lifecycle/owner-loss/crash tests and bounded telemetry; offline core remains dependency-light |

Use source checks for documentation only; Swift fixtures/builds for UI; native
and applicable ASan/UBSan/TSan coverage for new state/queues/DSP. Keep generated
software tests, physical device observations and human listening acceptance
separate. Build each candidate beside the currently working app. Do not run
every historical production render to validate an interface refactor.

The maintainer's broad confirmation of the current console is accepted. It does
not establish exhaustive Poly, reconnect, latency or future routing coverage.
Routine reversible implementation can proceed under the authorized brief;
bring back meaningful layout workflows and audible A/B choices. Publication,
new external services and destructive migrations retain their own authorization.

## References and related contracts

- [Current pickup](../HANDOVER.md), [roadmap](ROADMAP.md),
  [console architecture](../architecture/CONSOLE-ARCHITECTURE.md), [testing](../TESTING.md).
- [Creative/E-MU Xboard owner's manual](https://files.creative.com/manualdn/Manuals/TSD/11693/0x3ABF2A01/XBoard_En.pdf),
  especially pages 7 and 17–20; inspected 27 November 2026. Hardware reference,
  not evidence of the user's programmed knob map or MAM feature support.
- [Apple virtual MIDI source](https://developer.apple.com/documentation/coremidi/midisourcecreatewithprotocol%28_%3A_%3A_%3A_%3A%29),
  [virtual MIDI destination](https://developer.apple.com/documentation/coremidi/mididestinationcreatewithprotocol%28_%3A_%3A_%3A_%3A_%3A%29).
  Protocol-aware platform APIs are a candidate for the planned adapter; none
  are added by this document.
- [pwl.art](https://www.pwl.art/) is the existing visual reference; live retrieval
  was unavailable during this planning pass.
