# MAM Console

A local SwiftUI front end for two native keyboard instruments: **Acid**, the
existing monophonic voice, and **Poly**, an eight-voice synth for chords,
sustained textures and melodic parts. It provides sound controls, portable
presets, MIDI activity and stereo sample-peak meters alongside explicit device
selection and Start/Stop/Panic.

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
Quit an existing copy before rebuilding it; do not replace the app during a
playing session.
To build beside an existing app, use
`bash tools/build_console.sh --output-dir build/console-next`.
Quit the earlier console before opening `build/console-next/MAM Console.app`.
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
2. Choose **Acid** or **Poly** while stopped. Select a factory preset or load
   your own sound, then set the MIDI channel and CC assignments. Defaults are channel 1 and
   cutoff/resonance/envelope CC74/71/1; mappings apply to the next session.
3. Press Start. Preparing becomes Running only after native activation succeeds.
4. Play/release keys; use Poly for simultaneous notes. Adjust the controls and
   observe the meters. Panic clears
   held/sustained notes without ending the session; Stop tears the session down.
5. Save a preset to retain the instrument, sound and controller mapping. Stop
   before selecting another instrument or loading a preset; its complete
   validated initial sound is admitted before activation.

Changing the instrument resets its sound controls to the native defaults.
Choose a factory sound or load a saved preset afterward to restore a particular
sound. Factory sounds preserve your channel and CC assignments.

## Shape the sound

The console reads ranges, units and applicability from native metadata. Controls
that belong only to Poly are not offered for Acid. The initial output gain is
-18 dB; factory presets may use a lower level. Chords and resonance can change
perceived loudness, so compare sounds at a comfortable listening level.

| Control | Acid | Poly |
| --- | --- | --- |
| Waveform | Saw or square | Saw, square, triangle or sine |
| Cutoff / resonance | Shape the existing acid filter | Shape the polyphonic filter |
| Envelope amount | Existing filter-envelope modulation | Filter modulation from the note envelope |
| Attack / decay / sustain / release | Uses the established acid gate and decay | Shared amplitude/filter envelope, including held notes and release tails |
| Glide | Smooth pitch movement | Glide behavior within a reused voice |
| Drive | Timbre/saturation | Timbre/saturation |
| Tune | Transpose in semitones | Transpose all voices in semitones |
| Output | Overall software gain | Overall software gain |

Both instruments accept velocity, sustain CC64 and pitch bend (+/-2 semitones).
The existing configurable cutoff/resonance/envelope CC routes apply to either
instrument. Waveform, tuning, glide, drive and envelope stages currently use
the screen controls; automatic MIDI learn and additional controller routes
are future work.

Poly uses one ADSR envelope for amplitude and filter modulation. Attack, decay
and release durations take effect when that stage begins; release starts at
the note's current level and ends at zero. A separate filter ADSR is future
work. New free voices start at the played pitch; reused voices can glide from
their previous pitch. Tuning and pitch-wheel movement do not retrigger envelopes.
Continuous timbre controls are smoothed. Waveform changes use a short transition
rather than switching the waveform at an arbitrary sample.

Acid keeps last-note priority: releasing the newest note returns to the newest
remaining held or sustained note. Its default sound and gate remain the
compatibility reference. Poly holds up to eight sounding voices, including
release tails. New notes beyond that capacity can replace an older voice;
the stolen voice count makes this visible. Releasing another key does not
bring back a stolen note. Repeated note-ons for the same pitch retrigger one
voice, and one note-off releases it. Sustain retains released keys until the
pedal is lifted; Panic immediately clears notes and tails.

Poly uses a free slot first, then the oldest release tail, then the oldest
remaining voice. It briefly fades the replaced voice's last output to reduce
the discontinuity. This is a bounded transition, not an extra synth voice.

## Presets

The built-in sounds are **Acid Classic**, **Acid Square**, **Poly Keys**,
**Poly Pad** and **Poly Pluck**. They synthesize their sound locally and contain
no recordings. Save an edited sound as a portable `.mam-preset.json` file.

Version 2 presets carry the instrument, parameter values, MIDI channel and
three controller assignments. Existing version 1 four-parameter Acid presets
are migrated to Acid with the new controls at their legacy-compatible defaults.
Loading validates the complete preset before applying it; unknown fields or
instruments, duplicate/missing parameters, invalid waveform choices and malformed
files are rejected. Acid's inactive envelope-stage values must retain their
defaults; hiding them in the UI does not bypass validation.

Device preferences are separate from sound presets. A preset contains no
device selection, audio recording, effects rack or performance sequence and
does not save a complete project. Loading it does not start playback.

## Devices and recovery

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
Both instruments currently mix to mono and duplicate that mix to stereo, so
matching L/R meters are expected. Polyphony means simultaneous notes; it does
not imply stereo spread.
MIDI counters are aggregate observations, not a saved performance or event log.
Active voices include release tails; Poly's active note is the newest held or
pedal-retained voice, not a list of every sounding note. Held/sustained key counts
describe received key state and can include pitches whose voices were stolen.
The cumulative stolen count records capacity replacements during the session.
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
For Poly, also check sustained chords, a ninth note, retriggers and pedal
release. Verify that all release tails end and that Panic leaves exact silence.
The new musical controls and Poly sound still need this hardware/listening
acceptance; an offline test pass is not that verdict.

The [architecture plan](CONSOLE-ARCHITECTURE.md) describes the replaceable
backend and proposed supervised gRPC engine process. The current app uses an
in-process C ABI adapter; it has no RPC server, remote control, graph editor,
timeline, plugin hosting or audio recording. Live LFOs, effects, chip/percussion
instruments and groove sequencing follow the [musical roadmap](ROADMAP.md);
their graph counterparts are not connected to this keyboard console yet.
