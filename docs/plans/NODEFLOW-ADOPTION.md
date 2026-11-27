# What MAM takes from nodeFlow

The author's nodeFlow documentation informed this review. MAM adopts explicit
ownership, ordering, failure and overload contracts, not nodeFlow code or a
runtime dependency. The findings below describe MAM's existing implementation.

## The useful transfer

nodeFlow's strongest reusable idea is that ownership, ordering, failure and
overload are explicit contracts with executable checks. MAM benefits from that
discipline while keeping a sample clock and strict realtime constraints.

| nodeFlow practice / source | Application in MAM | Status |
| --- | --- | --- |
| Core owns state; adapters stay outside (`08_ARCHITECTURE`, `core/04`) | Separate graph/control ownership, offline workers, device I/O and callback processing | Runtime contract documented; larger core isolation remains planned |
| A run owns its data; failure publishes nothing (`core/02`, `10_ENGINE`) | Immutable render plans; completed artifacts only after validation; future graph swaps at block boundaries | File-job completion markers already exist; live graph swaps remain planned |
| Queue policy must be possible and observable (`11_CONCURRENCY` §5) | Reject or stage startup overflow; preserve ordered triggers; report lateness; coalesce meters only | Both feeders use bounded cursors; callback drains and telemetry have fixed limits and regressions |
| Deterministic clock and owned state (`core/01` §8, `core/05`) | Integer sample clock, per-node seeded RNG, serial/parallel/block-size parity | Stem placement and owned native noise tested; rational transport still needs work |
| Stable diagnostics and explicit recovery (`05_ERROR_REPORTING`, `core/03`) | Category/code/location plus user message; distinguish invalid input, timeout and comparison failure | Roadmap; current CLI messages are not a unified diagnostic contract |
| Debug assertions, TSan and isolated test layers (`core/05`, `11_CONCURRENCY` §6) | Separate debug/race presets; keep fixture tests independent of devices and production media | Debug/TSan presets implemented; existing suite passes |
| Build-time identity, including no-Git exports (`core/05`, `00_CHANGELOG`) | JSON build metadata; current revision/dirty state; same metadata in native result manifests | Implemented and regression-tested |
| Authoritative schemas and centralized conversion (`09_DATA_MODEL`, `04_FLOW_JSON_FORMAT`) | Generate docs/introspection from parameter contracts; validate units/layouts/versions at entry | Partial existing support; unify native/Python semantics in stages |
| Simulators reproduce real failures (`13_DEVICES`, `14_ROID_INTEGRATION`, `07_TESTING_A_CLIENT`) | Test plugin crash/hang, late reply, corrupt/short file, queue saturation and cancellation without hardware | Some file/process failures covered; plugin host itself remains unimplemented |
| Roadmap entries keep acceptance criteria (`12_ROADMAP`) | Each migration milestone has a runnable command, expected result and explicit remaining gap | Ordered milestones below |

## What was implemented in this pass

`mam --build-info` prints only JSON and opens no device. It includes the CMake
version, Git revision, dirty status, C++ standard, compiler, build type and
ASan/UBSan/TSan/LTO flags. The native version is defined once in CMake, not duplicated in the CLI banner. Source revision and
dirty status are resolved on every build, even after commits without a CMake
reconfigure. Unchanged metadata does not rewrite the generated header.

An archive with no repository reports `git_revision: "unknown"` and
`git_dirty: null`. A subtree inside another repository does not borrow that
repository's revision. Unknown identity is explicit. Build identity is metadata,
not a replacement for source/binary hashes or a clean-checkout requirement.

Native stem `result.json` now contains a `build` object. This is an additive
metadata change; audio samples, fades, DSP and existing releases are untouched.
The Python companion still records its own package/source hashes.

New `debug` and `tsan` configure/build/test presets are separate from default,
ASan/UBSan and release. TSan is rejected in combination with ASan, UBSan or LTO
instead of silently substituting options. No dependency was downloaded.

The new [execution contract](../architecture/ENGINE-CONTRACT.md) and agent guidance distinguish
implemented guarantees, rules for new work and unresolved legacy behavior.

## Findings and current resolution

These are static code-review findings unless a test is named; no live audio
device was opened to reproduce a playback failure.

1. **Session startup waited for a stopped consumer — fixed 23 November.**
   The old active path filled a `SpscCommandQueue<16384>` (16,383 usable
   entries), retrying before `srt.begin()` could start the consumer. It now
   preflights the three-second window and uses one owned ordered cursor for
   startup/refill. Tests cover capacity, overlapping loops, future one-shots,
   retries, cancellation and late dispatch. The later duplicate branch was
   unreachable and is removed. The single-graph feeder now shares the cursor
   and initial admission policy, with bounded finite timelines.
   See [refactoring details](REFACTORING.md).
2. **Legacy callback allocation/logging — prepared paths implemented.**
   Both renderer callbacks now use prepared routing/buffers, bounded event
   batches and numeric telemetry polled off-thread. The dedicated device-free
   harness measures first/variable blocks and C++ allocation/console output.
   General C allocation, locks, custom-node behavior and physical-device
   deadlines still need broader validation. Legacy offline `Graph::process`
   retains its dynamic maps/vectors; it is not used by prepared callbacks.
3. **Native noise ownership — implemented with explicit migration.** The old
   CLI seed configured an unused `mt19937`; chip consumed global C `rand()` and
   clap ignored the seed. Both now own their streams, with stable scope/ID seed
   derivation and graph/session propagation. Noisy fixtures compare partitions
   and worker counts. Chip and explicitly seeded clap samples intentionally
   change; unseeded clap samples remain exact. See [randomness](../architecture/RANDOMNESS.md).
4. **Offline worker lifecycle — bounded and tested.** `JobPool` now rejects
   full/closed admission, returns completion futures and defines drain versus
   cancel-pending shutdown. Concurrent joins are serialized; task exceptions
   propagate after siblings and cleanup finish. Failed renders discard partial
   output and rebuild state on retry. Running jobs must return cooperatively;
   there is no forced interruption or shutdown deadline. See
   [worker lifecycle](../architecture/OFFLINE-WORKERS.md).
5. **Graph guarantees still differ across paths.** Prepared realtime graphs
   reject unsupported cycles, invalid connections and layouts before processing.
   Offline topology retains insertion-order fallback. Mutable node access remains
   stopped-only and needs re-preparation after storage/configuration changes.
   A universal single-node re-entry witness remains future work.

## Ordered implementation milestones

| Priority | Bounded change | Acceptance evidence |
| --- | --- | --- |
| 1 | Session and single-graph bounded feeding implemented | Capacity, finite horizons, retries, ordering and cancellation have device-free regressions |
| 2 | Prepared callback routing/buffers and bounded telemetry implemented; expand verification | First/variable-block C++ allocation/output harness passes for supplied fixtures; broader node/device/wait/deadline coverage and node re-entry guard remain |
| 3 | Per-node native noise implemented; rational beat→frame conversion remains | Owned noisy-node fixtures match across partitions/workers; long-duration timing bounds and broader modulated-graph equivalence remain open |
| 4 | Bounded offline lifecycle implemented; unify structured diagnostics next | Full/closed admission, drain/cancel-pending, concurrent join and sibling-failure tests pass; diagnostic categories/locations and external-process timeouts remain separate |
| 5 | One authoritative node/parameter schema and explicit format migration | Generated docs match schemas; unknown/narrowing/invalid-unit inputs fail clearly; old fixtures migrate intentionally |
| 6 | Plugin/device adapter with its own execution process and capability handshake | Real-format fake plugin supports crash, hang, late response and architecture mismatch tests; no plugin work in callback |

The first milestone and the prepared-path part of the second are implemented.
See [prepared realtime scope](../architecture/PREPARED-REALTIME.md) before making broader safety
claims. Each later step can land independently after its acceptance checks.
Software tests do not approve a musical direction.

## What should not be copied literally

- nodeFlow's blocking inbox, dynamic state copies and throwing nodes suit a
  control/dataflow engine. They are unsuitable inside an audio callback.
- Coalescing triggers is useful for recomputing a latest value; collapsing
  scheduled notes would erase rhythm. Use event-specific queue semantics.
- Float32 signal ports are not a template for frame counters. Float32 loses
  unit resolution above 16,777,216; MAM keeps uint64 frame positions and durable
  identifiers separate from sample values.
- Do not add gRPC, ZeroMQ or protobuf merely to mirror the architecture.
  Current local file/process boundaries already serve the offline workflow.
- nodeFlow's documented fallback to data-only unknown nodes is useful in an
  editor; a production audio render should refuse an unknown sounding node.
- Its older roadmap mentions fetching doctest; MAM retains its pinned local
  vendor copy and offline configuration/tests.
