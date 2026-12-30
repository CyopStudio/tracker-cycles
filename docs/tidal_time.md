# Perform mode: Time (1.2)

Hold a pad and that part of the bar repeats; let go and the track is where it
would have been. Four tracks are rows, the bar is eight columns, and a line in
each row shows where that track is. What a pad does is ordinary Tidal around
the track, so it can be kept as code.

Original Tracker, the desktop app and a TrackerHead keyboard. Not on the Mini
(no pads).

## The pads

| Pads | Do |
| :--- | :--- |
| Rows | the tracks that play, d1-d8 and then m1-m8. Up / Down: the others |
| Columns 1-8 | the bar in eighths. Small squares are the notes that start there (faint while the track plays something other than its own bar), the line is where the track is |
| Column 9 / 10 | half speed / double speed |
| Column 11 | freeze: the last note that started repeats, in 1/16 |
| Column 12 | reverse |

Note, Instrument, FX1 and FX2 choose what holding a pad of columns 1-8 does:

| Key | Holding does |
| :--- | :--- |
| Note | loop: the pad's eighth. Two pads: from one to the other |
| Instrument | roll 1/16, from the pad's first note |
| FX1 | roll 1/32 |
| FX2 | jump: the track goes to that place and plays on from there |

Config > Perform sets what each button is: loop, jump, or a roll of 1/4 to 1/64.

## Controls

| Control | Does |
| :--- | :--- |
| Perform | Moves, and from there Time, and back |
| Pad | on while you hold it |
| Shift + pad | stays on; the pad again: off |
| Wheel | the length of the roll (1/64 to a bar), or of the loop that is on |
| Up / Down | the other tracks. What you are holding stays on |
| Play, Delete | everything back in time |
| Insert | keep: the track's code with it becomes a new block below, and plays |
| Screen 1-8 (Shift: the other eight) | mute |
| Song | Launch |
| Pattern, Shift + Perform | back to the code. What was held ends, what stays on stays on |

Keyboard (desktop app, TrackerHead): Ctrl+E, and again for Time. The letter rows
are the pads, F9-F12 the four keys, Page Up / Down the wheel, the arrows Up / Down
the tracks, Space back in time, Insert keep, Esc the code. A TrackerHead
box doesn't report keys let go: a pad stays on until you press it again.

## Good to know

- A pad is heard about 40 ms after the key, always in time: the player gets the
  new code from that moment on.
- It works on what you hear, so the moves of the Moves page are inside.
- A pad ahead of the line plays the part as it was in the bar before.
- Freeze, loops and rolls go on for as long as they are on; the song goes on
  underneath. Jumps count from where the song is.
- Evaluating or launching a track puts it back in time.
- With real Tidal (desktop app, GHCi) there are no notes in the pads.

## Code

- `tidal/editor/editor_time.cpp`: `TimePart` (per track: the part in 1/64, the
  jump, the speed) and `timeFn()`, its functions, outermost first: `rev`, `slow 2` /
  `fast 2`, `(a ~>)`, `linger n`, `(a <~)`. `timePlace()` is the same sum the
  other way round, for the line. `Editor::perfSync` sends it with the
  moves (`EditorOutput::punch`), one track at a time.
- The notes: `Scheduler::notes()`, a bit per 1/32 of the cycle, noted as the
  player asks for them. A track that Time changes keeps the ones it had
  (`holdNotes`).
- Tests: `tests/test_time.cpp` (every pad, key and speed: the note that plays is
  the one under the line), `tests/proto/session46`, `apps/desktop/tests/time.keys`.
- Flash: 5.7 KB, measured as in [tidal_launch.md](tidal_launch.md): 1,038,604 B,
  5.7 KB free above the TrackerHead reserve.

Not measured on a Tracker yet: the line moving in four rows while a full set
plays, and fast playing on the pads.
