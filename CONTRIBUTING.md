# Contributing

Start with a bounded, reproducible change. A focused improvement with evidence
is easier to review than a broad engine rewrite.

1. Follow [getting started](docs/GETTING-STARTED.md) and run the default tests.
2. Use a feature branch. Python work also needs the explicit environment and
   tests described in [python/README.md](python/README.md).
3. Explain the problem, resulting behavior and verification in your pull request.
4. Add a regression for a bug. For DSP, compare a fixed baseline and document
   frame counts, tolerances, latency/tails and intentional sound changes.
5. For concurrency, exercise ordering, saturation, cancellation and shutdown;
   use synchronization and the appropriate sanitizer presets.
6. Run `python3 tools/check_repository.py`, `git diff --check` and the local
   secret scan. Keep generated audio, private paths and credentials out of commits.

Tests and public examples must run without recordings, a device, network access
or the maintainer's workspace. Update docs and schemas when contracts change.
For implementation moves, follow the [C++ boundary plan](docs/architecture/CPP-BOUNDARIES.md)
and keep source extraction separate from timing or sound changes.
A passing offline test does not establish glitch-free realtime playback;
read the [execution contract](docs/architecture/ENGINE-CONTRACT.md).

Good first contributions: a clearer diagnostic, missing failure-path test,
parameter-unit documentation, recipe verification or a small guide improvement.
The [roadmap](docs/plans/ROADMAP.md) gives larger tasks with acceptance criteria.
Discuss substantial API and sound changes before implementation.

## Working decisions and evidence

Start with [the current pickup](docs/HANDOVER.md). MAM's roadmap, contracts and
reusable engineering decisions belong in this repository. Contributors do not
need a private parent checkout. Preserve historical evidence; distill portable
lessons instead of importing personal paths, recordings or raw device reports.

Routine reversible work proceeds within the agreed scope. Keep three judgments
separate: software verification, human listening/workflow acceptance and release
authorization. Record the actual source/configuration and limits of each check.
A generated test, visible meter or completed capture is not a listening verdict.
For an audible change, prepare a bounded comparison before expanding its scope;
preserve established behavior in mechanical refactors. Do not ask again for a
decision already given, or extend a narrow acceptance to unrelated behavior.

Keep the roadmap as the priority authority, HANDOVER as a short current pickup,
CHANGELOG as public change history, and topic contracts as canonical references.
The [standalone console/MIDI plan](docs/plans/STANDALONE-CONSOLE-MIDI.md) describes
the next documentation and UI work. New implementation and external publication
remain distinct actions; a planning document does not describe shipped features.

By submitting your own contribution, you agree to its inclusion under MAM's
MIT license. Keep third-party notices and identify reused code. No copyright
assignment is requested; contributors retain their credit.
