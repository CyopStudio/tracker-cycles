# Perform mode: Launch (1.2)

Every page's blocks as pads: tap one and it plays on its track from the next
bar on. The pages stay ordinary code; Launch only plays them.

Original Tracker, the desktop app and a TrackerHead keyboard. Not on the Mini
(no pads).

## The grid

| Pads | Are |
| :--- | :--- |
| Columns 1-8 | tracks d1-d8 (Rec: m1-m8), a row per page. A page with several blocks for a track has a row for each version |
| Column 9 | the row's blocks together. A page's first row is the whole page: tracks it has nothing for stop (Config > Perform > Launch: whole page can leave them playing). Its other rows ("verse 2") only swap in the blocks they have |
| Columns 10-12 | 12 snapshots: which blocks play, the mutes and the moves |

A pad is named after the block's first sound, or the start of its code. Green:
playing. Orange (blinking pad): queued. Blue: ready. Dark with a dim name: its
sample is still being loaded, or an empty snapshot.

## Controls

| Control | Does |
| :--- | :--- |
| Song | a quick press opens and closes Launch, also from another screen; held 0.35 s it is the launch menu. Shift + Song: setcps |
| Perform | Moves. Shift + Perform opens Launch from the code, and closes it |
| Pad | queue it |
| Shift + pad | stop the track (column 9: every track) |
| Note / Instrument / FX1 / FX2 | when: the next bar, or the next multiple of 2, 4, 8 bars; Config > Perform sets each button (1 to 16 bars). A block's own jumpIn / jumpMod doesn't count here |
| Play | what is queued, now |
| Delete | what is queued, not |
| Copy (or Insert), then a snapshot pad | save it. A plain tap brings it back |
| Wheel, Up / Down (Shift: 4 rows) | more pages |
| Rec | the columns are m1-m8 / d1-d8 |
| Screen 1-8 (Shift: the other eight) | mute the columns' tracks |
| Pattern | back to the code |

Keyboard (desktop app, TrackerHead): Ctrl+E, then Ctrl+L (Song). In the code
Ctrl+L still opens the launch menu, because a TrackerHead box doesn't report
keys let go. The letter rows are the pads, F1-F8 mute, F9-F12
are the "when"s, Space is now, Insert saves, Esc goes back.

## Good to know

- A pad whose sounds aren't loaded yet waits for them: what plays goes on, and the
  switch is at the next bar (or 2, 4, 8) after they are in. The top line says
  "loading sounds"; Delete takes it back.
- The switch is sample-accurate: the player gets the block at once, with
  `jumpMod`. Play, Delete come too late in the last quarter of a second.
- A track that switches loses its moves, as when you evaluate it. A snapshot
  brings its own; they come in a moment after the bar.
- The tempo doesn't change: a page's setcps is only sent when you evaluate.
- Snapshots are kept until the project is closed. They aren't saved to the card.
- A snapshot remembers a block by its place on its page: adding or removing
  blocks above it changes what it plays.
- At most 64 rows. The sounds of the pages on the screen are loaded first, then
  the other pages' into free memory.

## Code

- `tidal/editor/editor_launch.cpp`: the table of all pages' blocks
  (`launchScan`, read with the spare Program when it opens), `launch()` (what to
  play for each slot, handed to the output as `jumpMod`), `launchPoll()` (the
  editor follows when the switch has happened, also with the screen closed),
  snapshots. `perform_view.cpp` draws all three pages.
- `EditorOutput::requeue()`: cancel a switch still to come, or do it now
  (`Scheduler::cancelSwitch`, `switchNow`). Real Tidal gets the old or the new
  statement again.
- `banks::look()` counts the pages shown (`Editor::launchPages`) as needed.
- Tests: `tests/test_launch.cpp`, `tests/proto/session47`,
  `apps/desktop/tests/launch.keys`.
- Flash: 5.8 KB. The stock screens' controls (libs/NewDisplay) are built at
  -Os for it (2.6 KB less). With 22, 23 and 24 the image is 1,032,740 B:
  11.7 KB free above the TrackerHead reserve. Measured with xPack GCC
  10.3.1-2.3, whose 1.1.0 image is within 1 KB of the released one; Ubuntu's
  own 10.3 package makes images about 9 KB larger, so don't budget with it.

Not measured on a Tracker yet: opening it with many pages, a whole page
switching while a full set plays.
