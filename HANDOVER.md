# MAM current pickup

27 November 2026 · Community preview **0.1.0**

The local Release controller review **17b99e892174** on `feat/console-midi-observer` adds a 25-key input
display to Play and a banked, read-only controller monitor to MIDI. The selected
channel feeds both. Physical key state, pedal-sustained keys and the pitches
assigned to sounding or releasing voices appear separately. The verified
Play/Sound/MIDI workspace build was **b8e69ace130b**. The last console
confirmed in use is Release **be82b2720d9a**.

## Build and verify from a checkout

```sh
cmake --preset default
cmake --build --preset default --parallel
ctest --preset default --output-on-failure
bash tools/test_console.sh
bash tools/review_console_layout.sh build/layout-review-001
bash tools/console.sh build --release --output-dir "$PWD/build/controller-review-001"
```

Use new directories for subsequent candidates. After quitting an earlier app,
open the bundle built above with
`bash MAM_RELEASE.command "$PWD/build/controller-review-001/MAM Console.app"`.
See [launchers](docs/LAUNCHERS.md) and the [console guide](docs/MACOS-CONSOLE.md).

## Next work

1. Review MIDI → Monitor with the keyboard. Compare a held chord, pedal
   release, a ninth Poly note and a moved knob with the displayed notes and CCs.
   Check keyboard focus and VoiceOver, including the persistent Panic button.
2. Design the versioned control mapping and v2 preset compatibility before
   implementing Learn and pickup. Internal virtual notes and explicit MIDI
   output each have separate routing and ownership requirements.
3. LFO movement and effects remain the next audible milestone.

MAM owns its [engineering decisions](docs/decisions/README.md),
[migration ledger](docs/DOCUMENTATION-MIGRATION.md) and
[verification](docs/verification/README.md). The standalone extraction was
verified in a separate checkout at **e4faa90**. Follow the
[roadmap](docs/ROADMAP.md) and the [implementation plan](docs/plans/STANDALONE-CONSOLE-MIDI.md).
