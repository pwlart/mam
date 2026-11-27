# Documentation

Open the [latest console](../MAM_LATEST.command), browse [architecture](architecture/README.md) or choose a [plan](plans/README.md).

Start with [getting started](GETTING-STARTED.md), then render the
[DigitalMania studies](../examples/digitalmania/README.md).
For development continuity, read [the current pickup](HANDOVER.md) and the
[standalone console/MIDI plan](plans/STANDALONE-CONSOLE-MIDI.md).

| Topic | Reference |
| --- | --- |
| Portable Finder commands and safe build/open workflow | [Local launchers](LAUNCHERS.md) |
| Documentation ownership and retained history | [Migration ledger](DOCUMENTATION-MIGRATION.md) |
| Engineering rationale and compatibility choices | [Decision index](decisions/README.md) |
| Scoped software/device/listening evidence | [Verification index](verification/README.md) |
| UI hierarchy, visual vocabulary and accessibility | [Console design](architecture/DESIGN.md) |
| Commands and failure behavior | [CLI](CLI.md) |
| Read-only device discovery and MIDI input monitoring | [Hardware diagnostics](HARDWARE-DIAGNOSTICS.md) |
| Play an explicitly routed live acid voice | [Live MIDI](LIVE-MIDI.md) |
| Build and use the native SwiftUI console | [macOS console](MACOS-CONSOLE.md) |
| Portable MIDI mapping and sound-preset compatibility | [Controller maps](CONTROLLER-MAPS.md) |
| Console ownership and future RPC transport | [Console architecture](architecture/CONSOLE-ARCHITECTURE.md) |
| Tests, sanitizers and generated fixtures | [Testing](TESTING.md) |
| Hosted checks, retained logs and runner recovery | [CI](CI.md) |
| Offline preparation and analysis | [Python companion](../python/README.md) |
| Integer-frame PCM assembly | [Native stems](NATIVE-STEMS.md) |
| Offline session repetition, export layout and output migration | [Offline sessions](architecture/OFFLINE-SESSIONS.md) |
| Ownership, clocks and realtime boundaries | [Engine contract](architecture/ENGINE-CONTRACT.md) |
| Work priorities and acceptance criteria | [Roadmap](plans/ROADMAP.md) |
| Incremental implementation and verification | [Engine refactoring](plans/REFACTORING.md) |
| Prepared callbacks, capacity and diagnostics | [Prepared realtime processing](architecture/PREPARED-REALTIME.md) |
| Offline admission, cancellation and joined cleanup | [Worker lifecycle](architecture/OFFLINE-WORKERS.md) |
| Native noise seeds and sound migration | [Randomness](architecture/RANDOMNESS.md) |
| Exact rational clock and remaining integration | [Timing groundwork](architecture/TIMING.md) |
| Header/implementation ownership and extraction order | [C++ boundaries](architecture/CPP-BOUNDARIES.md) |
| Versioning and publishing | [Releasing](RELEASING.md) |
| DigitalMania provenance and migration boundaries | [norockstar integration](NOROCKSTAR.md) |
| Architecture lessons from nodeFlow | [nodeFlow adoption](plans/NODEFLOW-ADOPTION.md) |

## Technical references

[Audio core](architecture/MAMAudioCore.md) · [Offline scheduler](architecture/OFFLINETOPOSCHEDULER.md) ·
[Sessions](architecture/SESSION.md) · [Session buses](architecture/SessionBuses.md) ·
[Sidechains](architecture/Sidechain.md) · [Modulation](architecture/LFO.md) · [MAMIC](plans/MAMIC.md) ·
[Parameters](ParamTables.md) · [Graph schema](schema.graph.v1.json)

These describe the existing engine, including experimental paths and older
format sketches. An illustrative JSON fragment is not a validated runnable
session. The tested public entry points are the DigitalMania recipes and the
native stem/Python job contracts. Native strict schema validation, callback
allocation guarantees and general deterministic parallel synthesis remain gaps.
