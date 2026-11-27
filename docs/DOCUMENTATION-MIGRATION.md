# Documentation ownership and migration ledger

27 November 2026. This accounts for the 27 MAM audit Markdown records retained
in the private production workspace and the surrounding maintenance context.
Their names below identify provenance only; they are not links or prerequisites.
The original files and associated JSON/captures remain unchanged outside MAM.

The reusable contracts were largely already present. This pass adds MAM-owned
decision rationale, a verification index and design principles while retaining
canonical guide paths. It does not import raw private evidence or claim that
every historical test was rerun. Build/launcher independence is verified
separately, not inferred from a documentation move.

## Audit disposition

| Retained source record | Public owner and disposition |
| --- | --- |
| `MAM-CXX20-20261120.md` | [Getting started](GETTING-STARTED.md), [testing](TESTING.md), [C++ boundaries](architecture/CPP-BOUNDARIES.md): retain current portable toolchain/build contracts; old local setup remains historical |
| `MAM-PYTHON-BRIDGE-20261120.md` | [Python companion](../python/README.md), [native stems](NATIVE-STEMS.md): retain explicit offline jobs, schema and PCM contracts |
| `MAM-CROSSOVER-20261120.md` | [Production integration](NOROCKSTAR.md): retain the prepared-bus/native-assembly distinction; production audio and parity evidence remain private |
| `MAM-SECURITY-20261121.md` | [Security](../SECURITY.md), [releasing](RELEASING.md): retain source-only review/secret-scan practice; exclude investigation details and raw scans |
| `MAM-COMMUNITY-20261121.md` | [Repository ownership](decisions/0001-repository-ownership.md), [changelog](../CHANGELOG.md), [provenance](../examples/digitalmania/provenance.json): retain independent community origin and sample-free scope; preserve old repository privately |
| `MAM-REFACTOR-20261123.md` | [Refactoring](plans/REFACTORING.md), [compatibility decision](decisions/0002-compatibility-and-execution.md), [verification](verification/README.md): retain bounded cursor and extraction evidence |
| `MAM-REALTIME-20261123.md` | [Prepared realtime](architecture/PREPARED-REALTIME.md), [execution contract](architecture/ENGINE-CONTRACT.md): retain supported prepared paths and explicit probe limits |
| `MAM-WORKERS-20261123.md` | [Workers](architecture/OFFLINE-WORKERS.md), [compatibility decision](decisions/0002-compatibility-and-execution.md): retain admission, failure settlement and joined ownership |
| `MAM-RANDOMNESS-20261123.md` | [Randomness](architecture/RANDOMNESS.md): retain seed ownership and intentional sound migration; no universal determinism claim |
| `MAM-TIMING-20261123.md` | [Timing](architecture/TIMING.md), [C++ boundaries](architecture/CPP-BOUNDARIES.md): retain rational math versus unintegrated playback distinction; machine-local Git configuration is not a public prerequisite |
| `MAM-ASSEMBLY-20261123.md` | [C++ boundaries](architecture/CPP-BOUNDARIES.md): retain factory/session target ownership and consumer linkage contract |
| `MAM-SESSION-LOOPS-20261125.md` | [Offline sessions](architecture/OFFLINE-SESSIONS.md), [changelog](../CHANGELOG.md): retain frame placement/remainder changes and preserved reset/tail policy |
| `MAM-CI-20261125.md` | [CI](CI.md): retain bounded work, diagnostics and runner-versus-test distinction |
| `MAM-SESSION-EXPORT-20261126.md` | [Offline sessions](architecture/OFFLINE-SESSIONS.md), [CLI](CLI.md): retain channel/frame export correction and remaining planning limits |
| `MAM-HARDWARE-20261126.md` | [Hardware diagnostics](HARDWARE-DIAGNOSTICS.md), [verification](verification/README.md): retain discovery/input-monitor scope; exclude raw IDs/inventory |
| `MAM-LIVE-MIDI-20261126.md` | [Live MIDI](LIVE-MIDI.md), [console ownership](decisions/0003-console-control-and-lifecycle.md), [verification](verification/README.md): retain gate/release/default-selection behavior and scoped listener evidence |
| `MAM-LIVE-CONTROLS-20261126.md` | [Live MIDI](LIVE-MIDI.md), [console architecture](architecture/CONSOLE-ARCHITECTURE.md): retain configurable CC routing without assuming physical factory assignments |
| `MAM-GRAPH-BOUNDARY-20261126.md` | [C++ boundaries](architecture/CPP-BOUNDARIES.md), [verification](verification/README.md): retain Graph linkage/move ownership and compatibility evidence |
| `MAM-CONSOLE-20261126.md` | [Console guide](MACOS-CONSOLE.md), [console ownership](decisions/0003-console-control-and-lifecycle.md): retain shared session controller and replaceable local adapter |
| `MAM-CONSOLE-MIDI-20261126.md` | [Console architecture](architecture/CONSOLE-ARCHITECTURE.md), [console ownership](decisions/0003-console-control-and-lifecycle.md): retain process-owned successful client and owned per-session ports |
| `MAM-ACID-POLY-20261127.md` | [Console guide](MACOS-CONSOLE.md), [testing](TESTING.md), [verification](verification/README.md): retain instrument/preset compatibility and new-sound limits |
| `MAM-CONSOLE-DEBUG-20261127.md` | [Console architecture](architecture/CONSOLE-ARCHITECTURE.md), [control decision](decisions/0003-console-control-and-lifecycle.md), [observation decision](decisions/0004-observation-and-identity.md): retain receipts/capture/identity; exclude personal captures |
| `MAM-VISUALIZATION-20261127.md` | [Console architecture](architecture/CONSOLE-ARCHITECTURE.md), [observation decision](decisions/0004-observation-and-identity.md): retain bounded observer and analysis-versus-EQ distinction |
| `MAM-LIVE-DISPLAY-20261127.md` | [Console guide](MACOS-CONSOLE.md), [verification](verification/README.md): retain explicit Live/Hold and frame-derived progress; silent test is not a played-note audition |
| `MAM-CONSOLE-RELEASE-20261127.md` | [Console guide](MACOS-CONSOLE.md), [verification](verification/README.md): retain optimized build process and evidence; historical bundle locations are not portable defaults |
| `MAM-WAVEFORM-SCALE-20261127.md` | [Console guide](MACOS-CONSOLE.md), [observation decision](decisions/0004-observation-and-identity.md): retain bounded display-only Auto zoom rationale; raw recording stays private |
| `MAM-BUILD-LABEL-20261127.md` | [Agent rules](../AGENTS.md), [observation decision](decisions/0004-observation-and-identity.md): retain independent compiled identity and explicit unknown configuration |

## Surrounding context

| Retained parent context | MAM owner |
| --- | --- |
| MAM-specific AGENTS rules and working agreement | [AGENTS](../AGENTS.md), [CONTRIBUTING](../CONTRIBUTING.md): scoped autonomy, evidence, compatibility and release boundaries |
| Current handover and native-tools registry | [HANDOVER](HANDOVER.md): current source/binary distinction and next task; production keeps exact integration identity |
| Decisions D035–D060 | [Engineering decisions](decisions/README.md): topic-based rationale with source checkpoints and original dates; private numbering remains provenance, not public authority |
| Visual reference to pwl.art | [Design principles](architecture/DESIGN.md): dated token provenance, screen hierarchy and accessibility acceptance |
| nodeFlow documentation lessons | [nodeFlow adoption](plans/NODEFLOW-ADOPTION.md), [execution contract](architecture/ENGINE-CONTRACT.md): local canonical lessons, no sibling-repository dependency |
| Parent Finder launchers | MAM-owned tools/entry points; parent wrappers can delegate after standalone checks. Build, open and playback remain separate actions |
| Production history, source permissions, recordings and tribute | Retained exclusively in production; [NOROCKSTAR](NOROCKSTAR.md) explains the public boundary |

## Standalone repository follow-up, 27 November

| Source material | Canonical owner |
| --- | --- |
| Standalone and workspace integration, D060–D062 | [Console and MIDI plan](plans/STANDALONE-CONSOLE-MIDI.md), [verification](verification/README.md) |
| D063 keyboard, sustain and CC observation | [Console architecture](architecture/CONSOLE-ARCHITECTURE.md), [console guide](MACOS-CONSOLE.md) |
| D064 portable map format, migration and next mapping steps | [Map contract](CONTROLLER-MAPS.md), [MIDI Learn plan](plans/MIDI-LEARN.md) |
| Latest working console and historical build selections | [MAM release catalog](../launch/releases.json), [launcher guide](LAUNCHERS.md) |
| Reusable architecture and planning documents | [Architecture](architecture/README.md), [plans](plans/README.md), [structure and rollback](plans/REPOSITORY-STRUCTURE.md) |

The former parent standalone plan contained local paths, integrity evidence
and checkpoint commands. Its production-side history is retained as an
integration audit. Future MAM plans and executable selection live here.

## Maintenance rules

One topic has one canonical contract. Decision records explain why; verification
records state evidence; the roadmap owns priorities. Do not let a new report
become a competing specification. Keep current facts out of frozen historical
evidence unless adding a clearly dated follow-up.

Validate all relative links inside MAM and test portable commands from an
independent checkout. If guides are later grouped into subdirectories, update
links and retain small compatibility pages at published paths. Change schema
locations only with their consumers. No history rewrite or media move is needed
to complete this migration.
