# 0001 — MAM owns its engineering context

Decision dates: 21 and 27 November 2026. Recorded: 27 November 2026.
Status: adopted; standalone maintenance migration is incremental.
Source checkpoints: community root `f3a7b23`; planning handover `e895f2f`.

## Context and decision

MAM grew beside a private music production. That relationship supplied useful
engineering evidence, but contributors must be able to build, test and maintain
MAM without the music workspace. MAM owns its rules, current pickup, contracts,
decisions, roadmap, portable verification and launch tools. Production owns its
audio, source permissions, artistic choices, personal material and exact MAM
source/binary identities used for each render.

The 0.1.0 community snapshot was a specifically authorized fresh history, with
earlier development retained separately. It is not a standing permission to
rewrite history during cleanup. Ordinary organization preserves published
history and existing source provenance.

Curate missing knowledge into the existing canonical documents. Do not copy
private audits wholesale or maintain competing parent/child roadmaps. Retain
original private evidence unchanged; public summaries state their limits.
Portable examples synthesize their inputs and carry provenance. The optional
Python companion stays offline and independent of any parent environment.

## Alternatives and consequences

A combined music/tool repository would couple public builds to recordings and
private policy. A complete audit import would expose irrelevant local context
and duplicate contracts. Both were rejected in favor of independent ownership
and a curated migration ledger.

The existing source directories and guide URLs remain useful. Grouping or
renaming them is separate work, with link compatibility and generated checks.
Current priority is standalone maintenance and a focused console, followed by
the read-only controller HUD and bounded mapping/routing work. LFOs/effects
remain the next audible feature milestone; a supervised engine is later.

Technical verification, human listening/workflow acceptance and publication
authorization are separate. Routine reversible implementation proceeds within
the agreed scope. An accepted sound or historical rendering identity must not
be relabelled merely because newer source exists.

Canonical references: [contributing](../../CONTRIBUTING.md),
[release policy](../RELEASING.md), [production integration](../NOROCKSTAR.md),
[migration ledger](../DOCUMENTATION-MIGRATION.md) and
[current plan](../plans/STANDALONE-CONSOLE-MIDI.md).
