# MIDI Learn and pickup

The released [controller map](../CONTROLLER-MAPS.md) uses direct takeover. These steps extend the [console and MIDI plan](STANDALONE-CONSOLE-MIDI.md).

For **MIDI Learn**, let the player choose a target and explicitly arm a
capture in the running monitor. Record the selected source, session, channel
and event cursor at arm time. Read only later eligible CCs. Cancel or time
out if the source/session changes or a gap makes the first candidate
ambiguous. Present the received CC and any conflict. Require an explicit
choice to replace or swap, and keep a single-step undo. A draft may survive
the intentional Stop after capture. Apply it only while stopped and only if
the base map still matches. Arming, previewing and cancelling leave routing
untouched. This lets the player identify a knob before changing its effect.

**Pickup** needs a native, per-route state and a format that represents its
policy. A new mapped control should wait until its physical value reaches or
crosses the current target. Define equality in 7-bit controller space, handle
first observations and both crossing directions, and rearm when the GUI or
preset moves a target. Show observed and target values while waiting. Before
offering pickup, define how saving a sound with that map can round-trip
the new behavior. Keep the v1 map and existing v1/v2 sound-preset readers
on direct takeover. Hardware Learn and pickup need their own workflow checks.
