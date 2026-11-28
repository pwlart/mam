# Local MAM entry points

These launchers belong to MAM and work from any checkout location, including a
path with spaces. They resolve their own repository; the current shell directory
does not need to be MAM. No parent music project or global installation is used.

## Open the selected release

Quit any running console and double-click [MAM_LATEST.command](../MAM_LATEST.command).
The working release is selected by the `latest` name in the
[release catalog](../launch/releases.json). Every name pins a full Git revision
and a local build directory. Opening checks the executable, the signed bundle
and its Console build identity. It opens the app idle. A missing or mismatched
selection produces a diagnostic.

From the repository root, these commands prepare, locate and open the same selection:

```sh
bash launch/console.sh prepare latest
bash launch/console.sh path latest
bash launch/console.sh open latest
```

Prepare is for a source checkout containing the recorded Git object and the
[macOS build tools](GETTING-STARTED.md). It builds offline in a temporary local
clone at that revision, using its own build script, then places the verified app
in its registered directory. An existing verified selection is reused. A
conflicting or incomplete directory is reported and preserved. The build
operation never opens the app.

| Name | Console |
| --- | --- |
| `midi-learn-02` | Current MIDI Learn review, including System Reset during capture |
| `midi-learn` | First review candidate for learning knob assignments, conflict swaps and undo |
| `controller-maps` | Portable MIDI maps, confirmed working on 27 November 2026 |
| `controller-monitor` | Read-only keyboard and CC monitor |
| `workspaces` | Play, Sound and MIDI workspaces |
| `build-label` | Console and Core build-type display |
| `live-display` | Earlier ordinary console, built with its original recipe |

Use any name above in place of `latest`. The older ordinary console's original
Swift build metadata says Release. Its original build recipe predates the
dedicated native Release build. Individual Console and Core identities are
available inside each app.

To promote a tested build, register its source revision, destination directory
and original build recipe under a new name, verify `path NAME` and the app’s
two build identities, then update only the catalog’s `latest` selection.
New development builds and source-only commits do not change the selection.
The [structure plan](plans/REPOSITORY-STRUCTURE.md) records the rollback.

## Build and open are separate

From the repository root, build a new candidate without opening it:

```sh
bash tools/console.sh build --release
```

The first Release candidate uses `build/console-release`. Ordinary builds use
`build/console`. The wrapper refuses **any existing output directory**, including
an incomplete previous build. This preserves an existing or running app. For
subsequent candidates, choose a new path:

```sh
bash tools/console.sh build --release --output-dir "$PWD/build/console-review-001"
```

The build prints the exact open command. Quit any earlier Console, then run it:

```sh
bash tools/console.sh open "$PWD/build/console-review-001/MAM Console.app"
```

Open never rebuilds, searches for a newer/older app, selects devices, starts
playback or sends MIDI. It opens only the supplied executable bundle. If that
bundle is missing, it fails and prints a build/open example using an unused
candidate directory. Read the app's Console/Core labels for its actual version,
build type and revision; a folder name does not establish binary identity.

The underlying `tools/build_console.sh` interface is unchanged for existing
automation. It can replace an app in its output directory; callers of that
lower-level tool must still preserve running bundles. The new wrapper adds the
fresh-directory check. Build one console at a time because candidate bundles
use shared native build directories. Failed candidate directories are retained
for diagnosis rather than silently reused or removed.

To create a separate working checkout and prepare its latest app in one step,
use the [standalone checkout instructions](plans/REPOSITORY-STRUCTURE.md#work-from-a-separate-directory).

## Additional Finder commands

These commands live in `launch/`. Their original root filenames forward arguments
and return the same exit status.

| File | Action |
| --- | --- |
| `MAM_CONSOLE.command` | Open exactly `build/console/MAM Console.app`; no build |
| `MAM_RELEASE.command` | Open exactly `build/console-release/MAM Console.app`; no build |
| `MAM_HARDWARE.command` | Read-only discovery and optional timed MIDI input monitor; no playback or MIDI send |
| `MAM_PLAY.command` | Interactive explicit 60-second live acid session after device prompts; this action plays audio |

The two console commands accept one optional app path when invoked from Terminal:

```sh
bash MAM_RELEASE.command "$PWD/build/console-review-001/MAM Console.app"
```

The legacy commands keep their original default paths. Consumers can delegate
to a named selection or pass an explicit app path. A successful build does not change an existing wrapper's selection.
Hardware/play wrappers retain their helper exit codes and wait for Return only
when attached to a terminal. A failed console open likewise remains visible in
an interactive terminal. They never install dependencies automatically.

The hardware and live helpers expect `build/default/mam`. Build it explicitly
first if it is missing:

```sh
cmake --preset default
cmake --build --preset default --parallel
```

[Console build and use](MACOS-CONSOLE.md) ·
[Hardware diagnostics](HARDWARE-DIAGNOSTICS.md) · [Live MIDI](LIVE-MIDI.md)

## Verification

`bash tests/check_console_launcher.sh` runs generated fixtures in a checkout
path containing spaces, with fake build/open/hardware/play commands. It checks
fresh-output refusal, failure propagation, exact app selection, missing-app
guidance and wrapper forwarding without opening an app or touching devices.
It complements actual standalone build checks; it does not prove GUI operation
or hardware playback.
