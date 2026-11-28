# MAM current pickup

28 November 2026 · Community preview **0.1.0**

The maintainer reported “it is working” after testing the portable-map console.
The selected local Release is **b86c191065bc**. Quit any running console and
open [MAM_LATEST.command](../MAM_LATEST.command). On a fresh clone, first run
`bash launch/console.sh prepare latest`. Use [named releases](LAUNCHERS.md)
for earlier builds. The [map contract](CONTROLLER-MAPS.md) describes direct
routing and sound-preset compatibility.

Use [architecture](architecture/README.md) for implementation contracts and
[plans](plans/README.md) for the roadmap and future work. The
[repository structure plan](plans/REPOSITORY-STRUCTURE.md) records the migration.

## Try the MIDI Learn candidate

From this revision, run `bash launch/console.sh prepare midi-learn-02`, then
`bash launch/console.sh open midi-learn-02`. In **MIDI → Learn**, try the
[knob workflow](CONTROLLER-MAPS.md#learn-a-knob-in-the-review-console).
Record the controller and playback result before changing the latest selection.

## Build and verify from a checkout

```sh
cmake --preset default
cmake --build --preset default --parallel
ctest --preset default --output-on-failure
bash tools/test_console.sh
bash tools/review_console_layout.sh build/layout-review-001
bash tools/console.sh build --release --output-dir "$PWD/build/controller-map-review-001"
```

Use new directories for subsequent candidates. After quitting an earlier app,
open the bundle built above with
`bash MAM_RELEASE.command "$PWD/build/controller-map-review-001/MAM Console.app"`.
See [launchers](LAUNCHERS.md) and the [console guide](MACOS-CONSOLE.md).

## Next work

1. For detailed device coverage, review MIDI → Monitor with the keyboard. Compare a held chord, pedal
   release, a ninth Poly note and a moved knob with the displayed notes and CCs.
   Check keyboard focus and VoiceOver, including the persistent Panic button.
2. Review [MIDI Learn](plans/MIDI-LEARN.md) with a physical controller. Exercise
   Replace, Swap, Cancel, timeout and Undo, then restart with the learned map. Define native pickup and a compatible save format
   before enabling that policy. Virtual MIDI routing follows separately.
3. LFO movement and effects remain the next audible milestone.

MAM owns its [engineering decisions](decisions/README.md),
[migration ledger](DOCUMENTATION-MIGRATION.md) and
[verification](verification/README.md). The standalone extraction was
verified in a separate checkout at **e4faa90**. Follow the
[roadmap](plans/ROADMAP.md) and the [implementation plan](plans/STANDALONE-CONSOLE-MIDI.md).
