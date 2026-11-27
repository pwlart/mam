# MAM current pickup

27 November 2026 · Community preview **0.1.0**

The workspace review binary is Release **b8e69ace130b** on
`feat/console-workspaces`. **Play** opens with
the performance controls. **Sound** holds the full editor and preset files.
**MIDI** holds connections and the three existing CC assignments. The Inspector
shows requested and consumed control values, counters and full build identities.
Start, Stop, Panic, gain, signal and capture stay accessible in each workspace.

The last console confirmed in use is Release **be82b2720d9a**. Treat the new
layout as a separate workflow review. Read the Console and Core identities in
the app to identify a build. The native audio path is shared with the earlier
console. The app opens idle.

## Build and verify from a checkout

```sh
cmake --preset default
cmake --build --preset default --parallel
ctest --preset default --output-on-failure
bash tools/test_console.sh
bash tools/review_console_layout.sh build/layout-review-001
bash tools/console.sh build --release --output-dir "$PWD/build/workspaces-review-001"
```

Use new directories for subsequent candidates. After quitting an earlier app,
open the bundle built above with
`bash MAM_RELEASE.command "$PWD/build/workspaces-review-001/MAM Console.app"`.
See [launchers](docs/LAUNCHERS.md) and the [console guide](docs/MACOS-CONSOLE.md).

## Next work

1. Review the keyboard workflow on the candidate. Play a chord, hold the
   display, visit Sound and MIDI, then return to Play and export recent audio.
   Check the focus order, VoiceOver values and access to Panic.
2. Implement bounded, read-only controller telemetry before drawing the
   Xboard-inspired surface. Distinguish held input, sustained input and
   sounding voices, and preserve unknown CC values until observed.
3. Mapping/Learn, internal virtual notes, and explicit MIDI output each have
   separate data and routing requirements. LFO movement and effects remain
   the next audible milestone.

MAM owns its [engineering decisions](docs/decisions/README.md),
[migration ledger](docs/DOCUMENTATION-MIGRATION.md) and
[verification](docs/verification/README.md). The standalone extraction was
verified in a separate checkout at **e4faa90**. Follow the
[roadmap](docs/ROADMAP.md) and the [implementation plan](docs/plans/STANDALONE-CONSOLE-MIDI.md).
