# 0002 — Separate ownership refactors from sound migrations

Decision dates: 23–26 November 2026. Recorded: 27 November 2026.
Status: implemented in the named paths; broader timing and realtime work remains open.

## Context and decision

MAM's legacy engine mixed orchestration, scheduling and implementation in
headers. Mechanical extraction should clarify library ownership while retaining
PCM, event ordering and existing limits. Behavioral defects need separate
changes with explicit before/after evidence. A source move is neither a DSP
optimization claim nor proof of realtime safety.

| Boundary | Checkpoints | Selected approach |
| --- | --- | --- |
| CLI/session and feeding | `6c0ce8e`, `b85f541`, `ed3e3e9` | Compiled application/planning boundaries, owned finite cursors and bounded admission/refill |
| Prepared callbacks | `b0caba4` | Prepare routing/buffers before activation; bounded numeric commands and deferred diagnostics |
| Offline workers | `065a396` | Bounded admission, futures, joined cleanup; settle accepted siblings before propagating failure |
| Noise state | `b4a4cb9` | Owned seeded streams with explicit chip/seeded-clap sound migration |
| Transport and clock | `7ac97bf`, `61b6cf4` | Extract existing transport separately from new rational-clock mathematics |
| Factory/session/Graph | `a8c8915`, `54f3763`, `dd1b409` | Ordinary implementations in owning compiled targets; templates/small primitives remain visible |
| Session loops/export | `46122e1`, `e6337c4` | Separate corrections to frame placement/remainders and exported channels/frame counts |

## Alternatives and consequences

Moving every header into a `.cpp` would break legitimate template boundaries
without establishing better performance. Correcting all scheduling arithmetic
during extraction would obscure intended audio changes. Keep those changes
independently reviewable, using generated fixtures and saved-baseline comparisons
where compatibility is required.

Worker cancellation removes pending work; running code must return. Callback
probes establish only their tested configurations and measured operations.
Prepared graph validation does not imply the same policy in every offline path.
Rational timing is tested mathematics, not integrated playback timing. Loop
placement/export corrections do not close duration planning. Legacy manual
crossfader automation and clap bias remain separate behavior work.

Hosted CI results also retain their scope: `aa29cde` bounds runner demand and
improves retained diagnostics. An unallocated or cancelled runner did not test
its configuration; a different architecture or local pass does not replace it.

Canonical references: [C++ boundaries](../architecture/CPP-BOUNDARIES.md),
[execution contract](../architecture/ENGINE-CONTRACT.md), [refactoring](../plans/REFACTORING.md),
[prepared realtime](../architecture/PREPARED-REALTIME.md), [workers](../architecture/OFFLINE-WORKERS.md),
[noise migration](../architecture/RANDOMNESS.md), [timing](../architecture/TIMING.md),
[offline sessions](../architecture/OFFLINE-SESSIONS.md) and [CI](../CI.md).
