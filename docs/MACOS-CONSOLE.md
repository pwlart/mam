# MAM Console

A local SwiftUI front end for the existing monophonic live acid voice. It
provides device selection, Start/Stop/Panic, four controls, MIDI activity,
stereo sample-peak meters and portable JSON sound presets.

## Build and open

Requires macOS 14 or newer, a Swift 6 compiler and macOS SDK, CMake and Ninja.
Builds are offline; no package installation, account or signing identity is
required. Local builds use ad-hoc signing and are not notarized releases.
From the repository root:

```sh
bash tools/build_console.sh
open "build/console/MAM Console.app"
```

Alternatively, `bash tools/build_console.sh --open` builds and opens the app.
Construction, opening and device refresh do not start audio. Only **Start**
opens the selected live output; the app never changes hardware sample rate,
buffer size or default output and never transmits MIDI.

The app has its own native build directory and does not require an Xcode
project, package download or the CLI's parser targets. Its minimum deployment
target is compiled explicitly; running on the minimum OS itself remains a
separate compatibility check.

## Play

1. Select the audio output and MIDI input. Start with output volume low.
   For a keyboard connected by DIN, select the interface's MIDI input.
2. Set the MIDI channel and CC assignments. Defaults are channel 1 and
   cutoff/resonance/envelope CC74/71/1; mappings apply to the next session.
3. Press Start. Preparing becomes Running only after native activation succeeds.
4. Play/release keys, adjust the controls and observe the meters. Panic clears
   held/sustained notes without ending the session; Stop tears the session down.
5. Save a preset to retain the sound and controller mapping. Stop before loading
   another preset; its validated initial sound is applied before activation.

An audio device is remembered by stable UID. If a saved device is absent, select
another explicitly; the app does not silently reroute. With multiple MIDI
sources and no saved choice, an explicit selection is required. Refresh while
stopped to discover connections. Changing/removing a running device fails the
session; there is no automatic reconnect.

If an older console shows `MIDIClientCreate failed: -2` after discovery or a
refresh, quit it and rebuild/reopen with the client-lifetime fix. The earlier
version disposed its last CoreMIDI client after scanning, which Apple documents
can prevent subsequent client creation in that process. The corrected app
keeps one process-owned client and disposes only session ports when stopping.
This does not require changing macOS permissions or restarting MIDI services.
If discovery still fails, its operation and OSStatus remain visible; report
those details rather than assuming the keyboard is disconnected.

## What readings mean

Meters show the most recent completed block's channel sample peaks, refreshed
at approximately 30 Hz. They can miss a transient between polls and are not
true peak or loudness measurements. The lifetime peak is separate telemetry.
The synth is mono duplicated to stereo, so matching L/R meters are expected.
MIDI counters are aggregate observations, not a saved performance or event log.
Sample rate and buffer size describe the device; they are not measured latency.

Normal cleanup allows repeated sessions. If the OS cannot dispose a callback
safely, MAM disables it, retains its state and prevents another native session
in that process. Quit before retrying. OS calls can block; quit performs cleanup
off the main actor but has no hard time limit.

## Tests and next steps

```sh
bash tools/test_console.sh
cmake --preset default
cmake --build --preset default --parallel
ctest --preset default --output-on-failure
```

Swift fixtures and native lifecycle/renderer tests use generated data and fake
backends. They do not activate an audio device. Check actual device routing,
controls, release, repeated sessions and quit in a separate manual audition.
This app's initial checks do not replace that hardware acceptance.

The [architecture plan](CONSOLE-ARCHITECTURE.md) describes the replaceable
backend and proposed supervised gRPC engine process. The current app uses an
in-process C ABI adapter; it has no RPC server, remote control, graph editor,
timeline, plugin hosting or audio recording. Those are separate milestones.
