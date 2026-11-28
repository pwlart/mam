# Portable MIDI controller maps

Under **MIDI → Connections → Controller mapping**, stop the session and use
**Save map** to store the selected channel and three CC assignments. **Load
map** displays the imported values together. Press **Start** when ready to
use them with the selected input. To identify a knob, use **MIDI → Monitor**
during a session and read its CC number. The [example map](../examples/midi/three-knobs.mam-map.json)
uses channel 1 and CC16, CC17 and CC18.

## Learn a knob in the review console

1. Start a session with the input and channel you want to use. Open **MIDI → Learn**.
2. Choose Cutoff, Resonance or Envelope and click **Arm Learn**. When **Move a knob**
   appears, move one knob on that channel. The first eligible CC becomes the proposal.
   Sustain, channel-mode messages, notes and other channels are ignored.
3. Read the old and proposed CCs. If another control owns the new CC, the preview
   shows which assignment it would receive in a swap. **Cancel** discards the draft.
4. Press **Stop**, then **Replace assignment** or **Swap assignments**. **Undo
   assignment** restores both original routes after a swap. Start again to hear
   the change. Use **Save map** in Connections to keep it for another session.

Arming times out after ten seconds. A MIDI System Reset received while waiting
for the first knob cancels Learn. You can arm again immediately.
If the monitor misses input, playback fails,
or the input or base map changes, arm again. Normal playing continues with the
current routes throughout capture. The learned map uses the same direct response
and file format as a manually edited map.

## Version 1 file contract

Use the `.mam-map.json` suffix for saved maps. The JSON content identifies
the format. The required fields are `format` (`mam.controller-map`), `version`
(1), `channel` (1–16), `takeover` (`direct`) and `bindings`. Bindings may
arrive in any order. Each pairs one native `parameter_id` with a 7-bit `cc`
on the selected input and channel. All three destinations must appear once.

| Native parameter ID | Destination | Existing direct response to incoming value v |
| --- | --- | --- |
| 0 | Filter cutoff | 80 × 100^(v/127) Hz |
| 1 | Filter resonance | 0.6 × v/127 |
| 2 | Filter envelope amount | v/127 |

Each CC must be distinct and in 0–119, excluding sustain CC64. Channel-mode
messages 120–127 retain their native behavior. Extra fields, unsupported
versions or policies, missing routes and invalid assignments reject the whole
file before application. Input files are limited to 65,536 bytes. The
[JSON Schema](schema.controller-map.v1.json) describes the wire structure.
The decoder also checks uniqueness of source CCs across routes. Saving writes
bindings in destination ID order. Machine-specific endpoints stay in local
preferences. The file carries no preset values or instrument selection.

## Compatibility and precedence

| Action | Sound and instrument | Channel and CC assignments |
| --- | --- | --- |
| Load a version 1 sound preset | Restore Acid and fill newer parameters with their defaults | Restore the preset’s channel and three direct routes |
| Load a version 2 sound preset | Restore the saved instrument and sound | Restore the preset’s channel and three direct routes |
| Load a controller map while stopped | Preserve the sound, including current edits | Replace the four routing values together |
| Choose a factory sound | Load its sound and instrument | Retain the current map |
| Save a sound preset | Write the existing version 2 file | Include the current channel and routes |
| Save a controller map | Omit the sound | Write version 1 direct bindings |

The last explicit load determines the map. Loading files leaves device
selection and backend activation to the existing session controls. An invalid
load leaves the current configuration available for correction or playback.

The [MIDI Learn and pickup plan](plans/MIDI-LEARN.md) tracks hardware review and the remaining soft-takeover design.
