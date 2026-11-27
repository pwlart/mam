# Engineering decisions

These records preserve rationale that affects compatibility or ownership.
They are not a second API reference or a chronological task log. Current work
starts in [HANDOVER](../HANDOVER.md); priorities live in the
[roadmap](../plans/ROADMAP.md), and results in the [verification index](../verification/README.md).

| Record | Status | Scope |
| --- | --- | --- |
| [0001 — Repository ownership](0001-repository-ownership.md) | Adopted; migration proceeds in bounded steps | Independent tools, public knowledge and private production boundaries |
| [0002 — Compatibility and execution ownership](0002-compatibility-and-execution.md) | Implemented within the documented paths | Mechanical extraction, bounded work and explicit sound/timing migrations |
| [0003 — Console control and lifecycle](0003-console-control-and-lifecycle.md) | Implemented; future routing remains proposed | Native ownership, parameter receipts, presets and CoreMIDI lifetime |
| [0004 — Observation and artifact identity](0004-observation-and-identity.md) | Implemented | Capture, visualization, build identity and evidence limits |

Recorded on 27 November 2026 from the existing code/contracts and retained
development audits. Original decision dates and source checkpoints are stated
inside each record. This migration does not rerun historical tests or change
the accepted sound. The [migration ledger](../DOCUMENTATION-MIGRATION.md)
accounts for the source material without requiring access to the private workspace.

For a new decision, explain the problem, selected boundary, alternatives and
consequences. Label proposals and superseded choices explicitly. Update the
owning contract when implemented, and link evidence with its source/configuration.
Do not copy device identifiers, captures, user paths or secrets into a decision.
