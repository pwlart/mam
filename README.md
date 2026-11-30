# MAM — Maximum Audio Madness

MAM is a C++20 synthesizer and audio engine for macOS, created by
[norockstar / Matthias Thomas Gabriel Amminger](https://www.pwl.art/).
Play a bass line or a chord with the **MAM Console**, or use the **core** to
turn a pattern, a sequence of notes or a set of WAV files into audio. The
0.1.0 community preview includes original DigitalMania synthesis recipes.

| I want to… | Start here | What you need |
| --- | --- | --- |
| Play an instrument and shape its sound | [Play your first notes](#play-your-first-notes) | Console, a MIDI input and an audio output |
| Hear MAM with just my Mac | [Render your first WAV](#render-your-first-wav) | Terminal and the native build tools |
| Place recorded or synthesized parts on a timeline | [Arrange WAVs by frame](#arrange-wavs-by-frame) | Native CLI and PCM WAV files |
| Use the synth in my own C++ program | [Play a chord from code](#play-a-chord-from-code) | C++20 and the built MAM libraries |
| Make a change or hand work to another agent | [Develop and verify a change](#develop-and-verify-a-change) | A Git checkout and generated test inputs |

## Set up your Mac

Use Git, the Xcode Command Line Tools with a macOS SDK and C++20 compiler,
CMake 3.21 or newer, and Ninja. The SwiftUI Console also requires macOS 14+
and a Swift 6 compiler. Development and testing use Apple Silicon.
If a tool is missing, start with `xcode-select --install` for Apple's tools,
or `brew install cmake ninja` if you use Homebrew. Check your Swift compiler
with `xcrun swiftc --version`.

For a new checkout, run the following in Terminal. If you already have MAM,
open Terminal in that repository instead. All commands below run from its root.

```sh
git clone https://github.com/pwlart/mam.git
cd mam
```

Keep the Git history when cloning. The Console launcher builds a named
revision from that history. Native builds use the vendored dependencies and
run offline after checkout. Python is optional. [Setup and optional Python environment](docs/GETTING-STARTED.md)

## Play your first notes

Prepare the selected Console once, then open it. Quit any earlier copy before
opening another build.

```sh
bash launch/console.sh prepare latest
bash launch/console.sh open latest
```

After preparation, you can double-click **MAM_LATEST.command** in Finder.
The window opens **Idle**. To find the app bundle on disk, run
`bash launch/console.sh path latest`.

1. Open **Connections**. Choose the **Audio output** you listen through and the
   **MIDI input** carrying your notes. For a keyboard plugged into an interface
   by DIN, choose the interface's MIDI input. Match the keyboard's transmit
   channel to the channel under **Controller mapping** (default **1**).
2. In **Play**, choose **Poly → Sounds → Poly Pad** while stopped and start
   with a low output level. Press **Start** and wait for **Running**. Hold
   three keys together. The keyboard display shows the notes and the L/R
   meters show the synth output. **Acid** plays one note at a time.
3. Move **Cutoff** to change the brightness. For a slower string-like swell,
   open **Sound** and increase **Attack** and **Release** on Poly. **Panic**
   clears held and sustained notes immediately. **Stop** ends the session.
4. To keep a phrase, click **Export WAV + debug…** near the end of your
   playing and choose a new filename. This freezes up to the last ten seconds
   of MAM's stereo output and writes a Float32 WAV plus a JSON report. Export
   also works after Stop, before you start another session.

![Play workspace running Poly Pad with two held keys, one sustained key and stereo output meters](docs/screenshots/play.png)

In **Play**, blue keys marked **H** are held down. A pink key marked **S**
is still sounding under the sustain pedal. These screenshots show the native
Console with demo MIDI input, device names and signal readings.

| In the Console | What to do there |
| --- | --- |
| **Play** and **Sound** | Play exposes performance controls. Sound has the full instrument editor, envelopes and preset files. A saved sound preset includes its controller assignments. |
| **MIDI → Monitor** | Play a note or turn a knob to see incoming notes and CCs (MIDI Control Change numbers). The on-screen keyboard displays received notes. |
| **MIDI → Connections** | Set the input, output, channel and three knob assignments while stopped. Defaults are cutoff CC74, resonance CC71 and envelope amount CC1. A controller map saves the routes independently of the sound. |
| **Signal** and **Inspector** | Hold the waveform or spectrum to inspect a moment while audio continues. Inspector shows the requested value, the core's target and device diagnostics. The footer identifies both running builds. |

<details>
<summary>See where to connect a keyboard, shape a sound and check a MIDI knob</summary>

**Connections.** Choose your devices on the left. On the right, set the
channel and the CC numbers sent by your knobs. **Save map…** keeps these
assignments for another session.

![Idle Connections view with audio output and MIDI input selectors beside the controller map](docs/screenshots/connections.png)

**Sound.** Try moving **Cutoff** as a chord rings out. The waveform and
spectrum below the editor let you watch the sound change. Scroll down in
the editor to reach the rest of the envelope.

![Poly Pad sound editor with waveform, cutoff, resonance and envelope controls above the live signal display](docs/screenshots/sound.png)

**MIDI Monitor.** Turn your cutoff knob. With the default mapping, choose
the **CC 64–79** bank and watch **CC 74** for movement.

![MIDI Monitor showing the CC 64–79 bank and incoming notes on the keyboard](docs/screenshots/midi-monitor.png)

</details>

**To try MIDI Learn**, prepare and open the named review build. The catalog
currently selects `controller-maps` for `latest`. The Learn workflow is in
`midi-learn-02`.

```sh
bash launch/console.sh prepare midi-learn-02
bash launch/console.sh open midi-learn-02
```

While running, choose **MIDI → Learn**, select a target and press **Arm Learn**.
When prompted, move one knob. Read the proposed CC, press **Stop**, then
choose **Replace assignment** or **Swap assignments**. Start again to try the
route. [Console guide](docs/MACOS-CONSOLE.md) · [Controller maps and Learn](docs/CONTROLLER-MAPS.md) · [Named builds](docs/LAUNCHERS.md)

<details>
<summary>See a proposed knob swap in the MIDI Learn review build</summary>

Here the knob sent **CC 71**, which already controls resonance. After you
stop playback, **Swap assignments** gives CC 71 to cutoff and moves resonance
to cutoff’s previous number, CC 74.

![MIDI Learn review showing the proposed CC 74 and CC 71 swap while playback is running](docs/screenshots/midi-learn.png)

</details>

## Render your first WAV

This route works with the keyboard and audio interface disconnected. Build the
CLI, print its identity, and render the included kick and acid pattern.

```sh
cmake --preset default
cmake --build --preset default --parallel
./build/default/mam --build-info
./build/default/mam --rack examples/digitalmania/pulse.json \
  --wav build/first-pulse.wav --sr 44100 --bitdepth 32f --duration 12 --random-seed 12
```

Open `build/first-pulse.wav` in a player to hear the E-minor pattern. The file
is 12.25 seconds long including the default 250 ms tail. To change the groove,
copy `examples/digitalmania/pulse.json` to `build/my-pulse.json`. In the `kick`
pattern’s `stepsBars`, change the first bar from `x...x...x...x...` to
`x.......x...x...`. This drops the kick on beat two. Render again with
`--rack build/my-pulse.json` and a fresh WAV filename.

A **rack** describes instruments, their routing and a transport pattern. The
rack engine includes kick, clap, acid and chip synthesis, modulation, delay
and reverb. A **session** arranges racks. A **stem manifest** places existing
PCM audio on an integer-frame timeline. Use `--wav` for offline rack and
session work. [Runnable rack](examples/digitalmania/pulse.json) · [CLI](docs/CLI.md) · [Session rendering](docs/architecture/OFFLINE-SESSIONS.md)

### Arrange WAVs by frame

Try the native stem mixer using the WAV you just made. Save this JSON as
`build/first-mix.json`. It places one second of the pulse half a second into
a stereo mix, with a 10 ms fade at each end of the clip.

```json
{
  "schema_version": 1,
  "sample_rate": 44100,
  "channels": 2,
  "frames": 66150,
  "output_dir": "first-mix",
  "stems": [
    {
      "path": "first-pulse.wav",
      "destination_start_frame": 22050,
      "frames": 44100,
      "gain_db": -3,
      "fade_in_frames": 441,
      "fade_out_frames": 441
    }
  ]
}
```

```sh
./build/default/mam stems render build/first-mix.json
```

Open `build/first-mix/audio.wav` and inspect `build/first-mix/result.json`
for the frame count, sample peak, hashes and build identity. Paths resolve
beside the manifest. Each input must match the job's sample rate (44.1 or
48 kHz) and channel count (mono or stereo). One stereo frame contains one
left and one right sample. To layer several parts, add an entry per WAV with
its own start frame and gain. Use a fresh output directory on each run.
[Stem manifest reference](docs/NATIVE-STEMS.md)

### Play a chord from code

Use `mam::live::PolySynth` from `mam_live_core` when a program owns the
notes and their timing. It supplies the Console's eight-voice instrument
directly to a C++ caller. Apply note events at their frame positions and
call `process()` once per frame. For independent organ and string sounds,
give each part its own instance and envelope.

<details>
<summary>Build a two-second E-minor organ chord using the native libraries</summary>

After the default build above, save this as `build/chord.cpp`. It holds E,
G and B for one second, then renders the release. MIDI note numbers select
the pitches and the second argument to `noteOn` is velocity.

```cpp
#include "io/NativeAudio.hpp"
#include "live/PolySynth.hpp"
#include <array>
#include <cstdint>
#include <vector>

int main() {
    constexpr int rate = 44100;
    constexpr std::array<std::uint8_t, 3> chord{64, 67, 71};
    mam::live::PolySynth organ(rate);
    mam::live::PolySynthParameters patch;
    patch.waveform = 3;  // Sine
    patch.attackMs = 8;
    patch.sustain = 1;
    patch.releaseMs = 160;
    organ.setParameters(patch);

    std::vector<float> mono(2 * rate);
    for (auto note : chord) organ.noteOn(note, 80);
    for (std::size_t frame = 0; frame < mono.size(); ++frame) {
        if (frame == rate) {
            for (auto note : chord) organ.noteOff(note);
        }
        mono[frame] = organ.process();
    }
    mam::FloatWaveWriter output("build/first-chord.wav", rate, 1);
    output.append(mono);
    output.close();
}
```

```sh
xcrun clang++ -std=c++20 -Isrc build/chord.cpp -Lbuild/default \
  -lmam_live_core -lmam_io -framework AudioToolbox -framework CoreFoundation \
  -o build/first-chord
./build/first-chord
```

The result is a mono Float32 WAV, ready to open in a player. For a beat
underneath, `mam_dsp` exposes `KickSynth` and `ClapSynth` with velocity
triggers. Choose a common rate and channel layout for stems you plan to mix.
[Poly instrument](src/live/PolySynth.hpp) · [Percussion](src/instruments) · [PCM reader and writer](src/io/NativeAudio.hpp)

</details>

## If you get stuck

| Symptom | Next check |
| --- | --- |
| The launcher reports a missing console | Run `bash launch/console.sh prepare latest`, or prepare the same name you passed to `open`. |
| `Unknown MAM console selection` or no Learn tab | Check the names in your checkout's catalog. With a clean checkout on `main`, `git pull --ff-only` brings in published catalog updates. Prepare and open `midi-learn-02` for Learn. |
| Start is disabled or playing a key produces silence | While stopped, refresh Connections and select both endpoints. Once Running, check the channel and **MIDI → Monitor**. If notes arrive and the L/R meters rise, check the selected output and its monitor level. |
| A render refuses an existing destination | Give the next rack render a fresh WAV name, or change `output_dir` in the stem manifest for a new mix. |

[Release catalog](launch/releases.json) · [Device diagnostics](docs/HARDWARE-DIAGNOSTICS.md) · [Live MIDI CLI guide](docs/LIVE-MIDI.md)

## Develop and verify a change

For humans and coding agents, the [current handover](docs/HANDOVER.md)
identifies the selected build, review candidates and next work. Read
[AGENTS.md](AGENTS.md) and [Contributing](CONTRIBUTING.md) before editing.
Use [architecture](docs/architecture/README.md) for implementation contracts
and [plans](docs/plans/README.md) for proposed work.

| If the change concerns… | Start in | Verify with |
| --- | --- | --- |
| Instruments, graph or offline audio | [Graph and nodes](src/core), [instruments](src/instruments), [live voices](src/live), [stem renderer](src/offline) | Default build and CTest, then a short generated render with the same recipe, seed, sample rate and channel count on both revisions |
| Console controls, session state or MIDI mapping | [SwiftUI and native bridge](apps/macos), [console architecture](docs/architecture/CONSOLE-ARCHITECTURE.md) | `bash tools/test_console.sh` for device-free Swift fixtures. Use a hardware session for claims about a physical controller. |
| Python preparation, analysis or export | [Python worker and schemas](python/README.md) | The `python` preset and companion tests in their dedicated environment |

Run the native suite and repository checks after the default build.

```sh
ctest --preset default --output-on-failure
python3 tools/check_repository.py
git diff --check
```

For a UI change, `prepare latest` still builds the catalog's pinned revision.
To try **your checkout's edits**, build a candidate in a fresh directory,
quit the earlier app, and open that bundle explicitly.

```sh
bash tools/console.sh build --release --output-dir "$PWD/build/my-console-001"
bash tools/console.sh open "$PWD/build/my-console-001/MAM Console.app"
```

Record the command, build identity, seed, format, frame count and output
location when handing off a render. For an intentional sound change, include
a short listening comparison. Keep generated audio in `build/`. The
[testing guide](docs/TESTING.md) covers sanitizer presets and UI layout
fixtures. [Engineering decisions](docs/decisions/README.md) · [Verification records](docs/verification/README.md)

## More sounds and community

The **DigitalMania** studies build music from code. The native pulse runs with
the CLI alone. The optional Python companion generates a telephone exchange,
a YM-style chip phrase and a sonar dub, then MAM mixes their Float32 parts.
[Render the studies](examples/digitalmania/README.md) · [Example provenance](examples/digitalmania/provenance.json) · [Documentation index](docs/README.md)

Report reproducible bugs and focused proposals through
[GitHub issues](https://github.com/pwlart/mam/issues). MAM's own code and
original recipes are [MIT-licensed](LICENSE). The full DigitalMania recordings,
third-party stems and artwork are separate works. [Third-party notices](THIRD_PARTY_NOTICES.md) · [Governance](GOVERNANCE.md) · [Code of conduct](CODE_OF_CONDUCT.md) · [Security reporting](SECURITY.md)
