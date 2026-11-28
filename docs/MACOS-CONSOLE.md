# MAM Console

A local SwiftUI front end for two native keyboard instruments: **Acid**, the
existing monophonic voice, and **Poly**, an eight-voice synth for chords,
sustained textures and melodic parts. It provides sound controls, portable
presets, MIDI activity, stereo sample-peak meters, live waveforms and a
twenty-band spectrum alongside explicit device selection and Start/Stop/Panic.
A recent-output buffer can export a WAV and debug report without stopping
playback. Console and core build identities
are visible separately in the app.

## Build and open

For the portable Finder commands and a build wrapper that refuses existing
output directories, see [local launchers](LAUNCHERS.md). Building and opening
are separate actions. The lower-level commands below remain supported.

Requires macOS 14 or newer, a Swift 6 compiler and macOS SDK, CMake and Ninja.
Builds are offline; no package installation, account or signing identity is
required. Local builds use ad-hoc signing and are not notarized releases.
From the repository root:

```sh
bash tools/build_console.sh
open "build/console/MAM Console.app"
```

Alternatively, `bash tools/build_console.sh --open` builds and opens the app.

For a dedicated local Release build:

```sh
bash tools/build_console.sh --release
open "build/console-release/MAM Console.app"
```

Quit the other Console before opening this build. Release uses a separate
`build/console-native-release` core with CMake Release and checked native LTO,
plus Swift `-O -whole-module-optimization`. Both component identities report
Release; LTO is reported by the native core only. No sanitizer is enabled.
The existing default build remains optimized Swift with a RelWithDebInfo core.
An explicit `--output-dir` overrides either mode's default app destination.
These bundles are signed locally for testing, not notarized distribution builds.

The bottom strip shows **version · build type · commit · tag** for Console and
Core. Each component reports its own build. An ordinary build may pair a Release
Console with a RelWithDebInfo Core. Exact tags appear when present and missing
configuration displays as **Unknown build**.
Quit an existing copy before rebuilding it; do not replace the app during a
playing session.
To build beside an existing app, use
`bash tools/build_console.sh --output-dir build/console-visuals`.
Quit the earlier console before opening `build/console-visuals/MAM Console.app`.
Construction, opening and device refresh do not start audio. Only **Start**
opens the selected live output; the app never changes hardware sample rate,
buffer size or default output and never transmits MIDI.

The app has its own native build directory and does not require an Xcode
project, package download or the CLI's parser targets. Its minimum deployment
target is compiled explicitly; running on the minimum OS itself remains a
separate compatibility check.

## Workspaces

| Workspace | Controls |
| --- | --- |
| Play | Acid or Poly, factory sounds, 25-key input viewport, voice pitches, sustain, cutoff, resonance and envelope amount |
| Sound | Full instrument editor, Poly envelope stages, waveform, load and save |
| MIDI | Monitor with CC banks and recent messages. Connections with output, input, channel and three CC routes |
| Inspector | Per-control range, requested value, pending receipt and core target, loss counters, audio format and full copyable build records |

The session bar shows the current sound, routing, state, Start/Stop/Panic,
output gain and L/R peaks. **Modified** means the current sound parameter
values differ from those loaded. Returning all controls to their loaded values
clears the marker. It describes the sound relative to the selected preset or
instrument default, independently of channel or controller assignments.

Use **Connections** to jump to MIDI. On smaller windows Inspector temporarily
uses the workspace area. On wide windows it docks beside the editor. Select a
workspace or toggle Inspector to return. The signal dock, capture export and
component identities remain visible while the workspace scrolls. The zoom menu
offers Auto and 1×/4×/16×. Enlarge the analyzer to see its window and amplitude
range. Select Hold to inspect one frame. The retained capture has its own clock.

## Play

1. Open **Connections** and select the audio output and MIDI input. Start with output volume low.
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

## Save or load a controller map

While stopped, go to **MIDI → Connections → Controller mapping**. **Save map**
writes the current channel and three CCs. **Load map** replaces those settings
together and preserves the sound and device selections. Press Start to use
the assignments. Loading an existing sound preset also restores the routes it
contains. See the [map format and example](CONTROLLER-MAPS.md).

## Read the controller

In **MIDI → Monitor**, move a knob and look under **Recent MIDI input** for
its CC number. Select the bank containing that number to see its raw 0–127
value. Wide windows show sixteen CCs and narrow windows show eight at a
time. A dash means that the selected channel has yet to receive that value.
Pitch bend displays its signed displacement from center. Recent input retains
sixteen messages, newest first, and counts older entries displaced from the list.

Play a chord with Poly. Keys marked **H** are held and **S** marks a released
key retained by the pedal. The text gives the pitch and note-on velocity.
The arrows move the 25-key viewport through the MIDI range. The text covers
keys outside the viewport too. Release the pedal and watch the voice pitches
during their release. Hold nine distinct pitches to compare nine held keys
with eight assigned voices. The input and voice displays also appear in Play.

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
instrument. In the review console, [MIDI Learn](CONTROLLER-MAPS.md#learn-a-knob-in-the-review-console)
assigns knobs to those three routes. Waveform, tuning, glide, drive and envelope
stages use the screen controls.

Poly uses one ADSR envelope for amplitude and filter modulation. Attack, decay
and release durations take effect when that stage begins; release starts at
the note's current level and ends at zero. A separate filter ADSR is future
work. New free voices start at the played pitch; reused voices can glide from
their previous pitch. Tuning and pitch-wheel movement do not retrigger envelopes.
Continuous timbre controls are smoothed. Waveform changes use a short transition
rather than switching the waveform at an arbitrary sample.

For a clear control check, hold a note and compare Output or Tune first. A saw
or square gives the cutoff more harmonics to shape than a sine. Change Attack
before triggering a fresh note, and Release before releasing it: a stage already
in progress retains the duration selected when it began. Poly Glide affects
reused voices, so a new free voice does not necessarily demonstrate it. These
sound-design rules do not replace investigation of an unresponsive control.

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

## Control feedback and recent output

A report that parameter changes did not change the sound led to a reproduced
UI problem: an older renderer snapshot could replace a newly requested value
after the command had been accepted but before it had been applied. The console
now forwards coalesced changes immediately and retains each requested value
until the renderer acknowledges its command receipt. Acceptance, application
and an audible result remain distinct. This repair alone does not establish
the historical cause of every reported unchanged sound.

Open **Inspector** and select a control to compare **Requested** with **Core target**. Core
values are applied targets; smoothing can still be moving the sound toward
them. Incoming mapped MIDI controls win a conflict in the same audio block,
and the feedback identifies that override rather than silently treating a
different value as the requested result.

The console keeps the latest **ten seconds** of its post-gain software output
in a bounded in-memory ring, with twelve seconds of allocated capacity to give
snapshot readers room. It captures stereo Float32 at the session's actual
sample rate. It does not record a microphone or interface input, change the
sound, write files automatically, or record what the hardware actually played.
Capture failure is reported separately and does not stop audio playback.

Use **Export WAV + debug…** to freeze the recent audio and its debug context,
then choose a new WAV name. Taking time in the save dialog does not move the
selected audio window; Cancel discards the detached snapshot without writing
files. The export contains:

- Exact recent Float32 stereo PCM, without normalization, resampling or dither.
- A sibling JSON file with frame range, sample rate, capture losses/faults,
  peak/RMS values and a PCM identity hash.
- Separate Console/Core build records, requested preset and pending controls,
  plus the core's parameter targets observed when Export was clicked.

The files are written on a separate export queue. Existing WAV or JSON names
are refused; the completed sidecar marks the exported pair. The SHA-1 value is
an identity comparison for the PCM, not a security signature. The parameter
context is observed **at export** (the button click), not a frame-aligned
automation history for the entire ten-second clip. Peak/RMS are neither
true-peak/LUFS measurements nor
driver-latency measurements.

Export works while Running and after Stop if completed audio remains. Starting
a new session clears the previous session's retained history. When the session
keeps running, silence eventually replaces older notes in the rolling window;
export near the behavior being investigated. A capture with a reported fault
can still preserve the last complete frames before that fault.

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

## Live waveform and twenty-band spectrum

The **Signal** panel shows separate L/R waveform envelopes and an LED-style
frequency display. They read MAM's recent post-gain output; there is no new
microphone input, audio routing or sound processing. The twenty bands provide
an EQ-style view of frequency energy, not editable equalizer gains.

The waveform covers about **80 ms**, reduced to 256 minimum/maximum columns per
channel so short peaks survive drawing. **Auto** zoom is the default: it makes
quiet generated output visible using bounded 1×–256× visual magnification.
The first audible frame establishes the range; louder peaks reduce zoom
immediately, and quieter signal increases it gradually over about one second.
Silence and near-zero noise do not drive increasing gain. Hold freezes the
scale with its frame. Fixed **1×**, **4×** and **16×** remain available.

The displayed ± amplitude range, Auto gain and unscaled peak in dBFS make the
magnification explicit. A warning indicates peaks outside the visible range.
Zoom changes only the drawing: stored samples, audio gain and spectrum levels
stay unchanged. The display is a recent moving window, not an oscilloscope
with a phase trigger. Quiet sound can look nearly flat at a fixed low zoom;
Auto addresses that without increasing playback volume.

The spectrum uses twenty logarithmic bands from **20 Hz to 20 kHz**. Bar height
shows per-band RMS energy on a **−90 to 0 dBFS** scale. A Hann-windowed FFT uses
the session's actual sample rate, and its size adapts to keep useful frequency
resolution. Left and right powers are averaged separately, so opposite-phase
stereo does not disappear through a mono sum. Bands wholly above Nyquist are
dimmed; a band crossing Nyquist includes only its available frequency range.
These are frequency-energy estimates, not LUFS,
true-peak, calibrated acoustic SPL or an equalizer transfer curve.

Visuals update at up to about **15 Hz**, with only one request outstanding.
**Live** is selected by default and on each new Start. The selected mode is
highlighted explicitly: **Hold** freezes only the display, and selecting **Live**
resumes fresh readings immediately. Audio and controls continue in either mode.
The displayed audio position advances as completed frames arrive, including
silent frames; it freezes with Hold. A silent output message explains a flat
trace. Press Start and play MIDI notes to produce a visible waveform; for quiet
output, try 16× visual zoom. Opening the app never starts audio automatically.
Stop keeps the last view; a new Start clears it and resets the display to Live.
A visualization error is shown separately and does not fail playback. The
existing WAV/debug export still freezes its own ten-second window when clicked;
Hold does not freeze that rolling audio history.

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
After the control repair, the maintainer confirmed that the console at
`7a9571e` works and is open. This confirms basic operation, not exhaustive
Poly/control/recovery coverage. Export recent output when investigating a
discrepancy; an offline test pass is not an audible verdict. Generated tests
also cover command receipts, stale telemetry, ring snapshots, export
failure/overwrite behavior and independent build metadata. Waveform and spectrum
fixtures use generated tones, silence, stereo phase and transient cases;
manual playing remains a separate check of the live display.

The [architecture plan](architecture/CONSOLE-ARCHITECTURE.md) describes the replaceable
backend and proposed supervised gRPC engine process. The current app uses an
in-process C ABI adapter; it has no RPC server, remote control, graph editor,
timeline, plugin hosting or general performance recording. Recent-output debug
capture is a bounded diagnostic facility. Live LFOs, effects, chip/percussion
instruments and groove sequencing follow the [musical roadmap](plans/ROADMAP.md);
their graph counterparts are not connected to this keyboard console yet.
