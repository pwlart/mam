# Console design principles

27 November 2026. This is MAM's portable design reference. It separates the
existing visual vocabulary from the proposed workspace reorganization; the
[implementation plan](../plans/STANDALONE-CONSOLE-MIDI.md) defines delivery stages.
The workspace candidate implements the persistent frame and responsive inspector.
No website, parent directory, custom font download or network service is needed
to render the console.

## Visual vocabulary

The maintainer selected [pwl.art](https://www.pwl.art/) as a visual reference.
Source inspection on 20 November recorded paper `#faf9f6`, ink `#17191e`,
pink `#ed209b`/`#ad0869`, blue `#009ce6`/`#00699a`, secondary ink `#62656b`
and rules `#dcdedc`. The site used condensed headings, sans-serif body text and
monospaced technical labels. These are dated observations, not a claim about
the current website or a requirement to copy its page layout. Live retrieval
was unavailable during the 27 November planning pass.

The existing native console adapts that vocabulary to dark surfaces, cyan
signal accents, magenta controls and system fonts. Keep native text/input
behavior and offline assets. Reduce decorative mastheads and repeated section
labels when they compete with playing. Do not assume a web palette passes
contrast checks in every native state; verify actual foreground/background pairs.

## Information priority

| Priority | Display policy |
| --- | --- |
| Session and safety | Start/Stop, Panic, actual state, output level, peaks and actionable faults remain visible outside workspace scrolling |
| Current musical context | Instrument, selected sound/modified state and useful performance controls stay close to the playing surface |
| Signal | Compact waveform and twenty-band spectrum; explicit Live/Hold, visible scale mode and capture/export availability |
| Identity | Separate Console/Core version, build type and short revision remain visible; show tag/modified state when present |
| Setup and inspection | Connections, channel/maps, full identities, command receipts, raw IDs and bounded event history appear on demand |

The candidate’s Play/Sound/MIDI workspaces share one session and polling owner. Play
prioritizes performance, Sound exposes detailed instrument parameters and MIDI
offers controller mapping/monitoring. An inspector adds context without making
an idle setup column permanent. Stopped-only preset/instrument rules remain
visible until a separately verified live-change contract replaces them.

Tooltips explain units, mapping and behavior; they are not the only location
for a value, control name, error or send-state indication. Spectrum bands are
analysis, not an audio EQ. Auto waveform magnification is drawing, not gain.
Unknown hardware knob positions stay unknown until observed.

## Interaction and accessibility

- At the existing 980×820 window size, keep transport, Panic and faults reachable
  without outer horizontal scrolling. Dock the inspector when space permits;
  use an overlay or focused detail at smaller widths.
- Provide meaningful VoiceOver labels and values, logical keyboard traversal,
  native focus indications and keyboard control adjustment. Text-entry focus
  must suppress musical keyboard shortcuts.
- Combine colour with text, shape or position. Pending/applied/failed controls,
  sustain and held notes, MIDI receive/send and Live/Hold remain distinguishable
  without colour alone.
- Respect increased text size, contrast and reduced motion. Avoid blinking or
  unnecessary animation; retain real signal information with bounded refresh.
- Preserve readable numeric values and explicit units. Full hashes and endpoint
  identifiers should be copyable in details without consuming the main workspace.

The future controller HUD uses an original generic layout inspired by the
Xboard 25. Device profiles describe positions/capabilities; mappings describe
message-to-target behavior; neither duplicates native parameter ranges.
Read-only observation precedes interactive notes or output routes. See the
plan for note ownership, soft takeover and explicit-send requirements.

## Review fixtures

Review Acid and Poly, stopped/preparing/running/failed sessions, unavailable
devices, long names, pending controls, silence, active signal, Hold and export
errors. Capture normal/narrow/large-text layouts; check keyboard and VoiceOver
navigation and actual contrast. Verify that switching workspaces does not
restart polling, clear capture or change playback. A screenshot is layout
evidence, not proof of usable hardware control or audible behavior.
