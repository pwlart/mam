# MIDI Learn and pickup

The released [controller map](../CONTROLLER-MAPS.md) uses direct takeover. These steps extend the [console and MIDI plan](STANDALONE-CONSOLE-MIDI.md).

The review implementation follows the [knob workflow](../CONTROLLER-MAPS.md#learn-a-knob-in-the-review-console).
The first monitor request submitted after Arm establishes the event cursor.
The player then sees the movement prompt. The deadline is ten seconds from Arm. Capture
uses the selected input, session, channel and base assignments. It scans only
new events and cancels on a gap, reset, input loss or timeout. The draft
survives an intentional Stop and requires explicit replacement or a two-route
swap. The player can undo one confirmed change while stopped.

For hardware review, try an unused knob and then one mapped to another target.
Check the channel, old and proposed routes, Cancel, Stop and Apply, next Start,
Undo and a saved map reload. Record the result before promoting the candidate.

**Pickup** needs a native, per-route state and a format that represents its
policy. A new mapped control should wait until its physical value reaches or
crosses the current target. Define equality in 7-bit controller space, handle
first observations and both crossing directions, and rearm when the GUI or
preset moves a target. Show observed and target values while waiting. Before
offering pickup, define how saving a sound with that map can round-trip
the new behavior. Keep the v1 map and existing v1/v2 sound-preset readers
on direct takeover. Hardware Learn and pickup need their own workflow checks.
