# 0004 — Observe actual output and identify the built artifact

Decision date: 27 November 2026. Recorded: 27 November 2026.
Status: implemented. Source checkpoints: `7a9571e`, `2a6d924`, `5c59453`,
`36f26b0`, `d8deeb6`, `be82b27`.

## Context and decision

Reported inaudible parameter changes and a near-flat waveform needed inspectable
output. GUI sessions retain bounded recent post-gain Float32 audio. Export
detaches the latest ten seconds before showing the save dialog, survives Stop,
and writes off the audio/control queues. A new Start clears old history.
Capture errors are independent of playback failures. This records generated
software output, not microphone input or the physical interface's output.

Waveform/spectrum analysis reads a bounded window of the same history outside
the audio callback. Hold freezes the view only; every new Start selects Live.
The displayed audio position comes from received frames. Silence, unavailable
data and frozen display state must remain distinguishable.

A quiet capture reproduced the apparent flatline at the previous fixed scale.
The repair is labelled bounded Auto visual zoom, with fixed alternatives and
unscaled peak/range information. Raising audio gain to repair drawing would
change the instrument and captured evidence. The twenty bands visualize
frequency energy; they do not process the sound as an equalizer.

Console and Core each report their compiled version, build type, commit and
optional exact tag. Preserve modified/unverified markers and unknown metadata.
The app's directory name and current Git checkout cannot relabel a loaded
binary. An optimized console may accurately report a different build type from
its native core. Review candidates are built beside the running application.

## Consequences and limits

Capture context describes the Export click, not an event-aligned parameter
timeline for the whole clip. Visual activity does not establish listening
acceptance, true-peak/loudness measurements, physical latency or realtime
deadlines. Private captures remain local unless explicitly shared.

The maintainer confirmed that the current console works after the scale and
identity fixes. That broad confirmation is distinct from exhaustive Poly,
controller or device-recovery coverage. Keep source tests, hardware observations
and listener responses separately labelled in the verification index.

Canonical references: [console architecture](../architecture/CONSOLE-ARCHITECTURE.md),
[console guide](../MACOS-CONSOLE.md), [testing](../TESTING.md) and
[verification](../verification/README.md).
