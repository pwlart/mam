# CLI guide

All examples assume the repository root and a default build.
Use `./build/default/mam --help` for the complete engine option list.

| Task | Command |
| --- | --- |
| Build identity, JSON, no device | `./build/default/mam --build-info` |
| Read-only audio/MIDI inventory | `./build/default/mam hardware list` |
| Interactive local MIDI check | `bash tools/check_hardware.sh` |
| Play a short live MIDI acid session | `bash tools/play_midi.sh` |
| Native synthesis | `./build/default/mam --rack examples/digitalmania/pulse.json --wav build/pulse-001.wav --sr 44100 --duration 12 --random-seed 12` |
| Frame-accurate PCM assembly | `./build/default/mam stems render path/to/mix.json` |
| Optional Python capability report | `./build/default/mam tools doctor` |
| Optional Python job | `./build/default/mam tools run path/to/job.json` |

A graph render without `--wav` may open the audio device. Start with offline
rendering. The live session path has known startup and callback limitations;
see [the roadmap](plans/ROADMAP.md).

The [live MIDI guide](LIVE-MIDI.md) explains the separate command that produces
audio, including explicit output/source selection, release/sustain and session
limits. `mam live --help` does not activate hardware.

The [hardware guide](HARDWARE-DIAGNOSTICS.md) explains input-only MIDI monitoring,
explicit source IDs, report fields and capture limits. These commands never
start audio playback, transmit MIDI or play instruments from the keyboard.

## Offline mixing and jobs

`--session your-session.json --wav build/session-001.wav --sr 48000` renders
an offline session with its declared mono/stereo layout (stereo by default).
The selected file format and frame report use the rendered channel count.
Parsed session and bus channel counts other than 1 or 2 fail before rack
loading/output creation. This is a layout check, not strict JSON Schema
validation. Loop, duration and reset semantics are described in
[offline sessions](architecture/OFFLINE-SESSIONS.md).

[Native stem manifests](NATIVE-STEMS.md) define sample rate, channels, exact
frames, fades and source windows. Inputs are PCM WAV; compressed audio needs
explicit decoding. File paths in manifests resolve relative to the manifest.
New output directories prevent accidental replacement. Failed work is not
a completed result; require a successful exit and the result manifest.

[Python jobs](../python/README.md) use a separate schema and process. Runtime
selection is explicit:

```sh
./build/default/mam tools --python "$PWD/.venv/bin/python" \
  --worker-dir "$PWD/python" --timeout 300 doctor
```

Native `--schema-strict` currently fails with exit 3; it does not silently
approve input. Python's `validate` operation supplies real Draft 2020-12
preflight. Neither a local job nor a plugin path is an untrusted-code sandbox.

## Reproducibility

Record the recipe, source hashes, seed, sample rate and build information.
For native PCM assembly, ordered Float32 summation is tested. Native chip/clap
noise now uses [owned streams and explicit seed precedence](architecture/RANDOMNESS.md),
including session racks. Fractional timing, modulation/reset semantics and
summation order remain broader limits; a seed is not proof of arbitrary graph
equivalence across thread/block counts.
