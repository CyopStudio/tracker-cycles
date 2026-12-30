# Perform mode: Moves (1.2)

48 pads that change the tracks that are playing, without touching their code.
A move is ordinary Tidal: a function in front of the track (`ply 4 $ ...`) or a
control behind it (`... # cutoff 900`), so any move can be kept as code.

Original Tracker, the desktop app and a TrackerHead keyboard. The Mini has no
pads: it needs its own layout and doesn't open the mode yet. The mode's other
pages are [Time](tidal_time.md) (Perform again) and [Launch](tidal_launch.md)
(a quick press of Song).

## Controls

| Control | Does |
| :--- | :--- |
| Perform | open, also from another screen; again: Time, and back |
| Pattern | back to the code (held: its mutes and pages, as always). The moves that are on stay on. Shift + Perform does the same |
| Song | Launch |
| File, Config, Params, Master, the Sample keys | close it and do what they do from the code |
| Screen 1-8, Shift + Screen 1-8 | d1-d8, m1-m8 in / out: the tracks the moves work on. Opens with the current block's track in |
| Pad | the move: a tap leaves it on (again: off), held 0.3 s (Config > Perform can change it) or longer it ends when you let go, and what was on in its column before comes back |
| Note / Instrument / FX1 / FX2 | when the next moves work: always, fill (the last beat of the bar), every 4 bars, sometimes (50 %). Moves.txt can change them |
| Wheel (Shift: 4 steps) | how much, for the last move pressed |
| Shift + pad | prepare a move for the drop (orange frame) |
| Play | the drop: at the next bar what is on ends and what is prepared starts; again: call it off |
| Insert | keep: each track's code with its moves becomes a new block below the one that plays, and plays. Undo takes the code back |
| Delete | all moves off, prepared ones too |
| Rec | the Screen keys mute d1-d8 (Shift: m1-m8) instead; again: the tracks |

Keyboard (desktop app, TrackerHead): Ctrl+E opens (again: Time), Ctrl+L is
Launch, Esc closes. The
letter rows are the pads by position (`1` = pad 1, `q` = 13, `a` = 25, `z` =
38), with Shift prepared. F1-F8 are the tracks (Ctrl or Shift: m1-m8), F9-F12
the "when"s, Space the drop, Insert keep, Delete clear, Tab Rec, Up / Down the wheel.
A TrackerHead box doesn't report keys let go, so its moves always stay on.

## Your own moves: Moves.txt

`/Tidal/Moves.txt` on the card is for every project, `Moves.txt` in a project's
folder for that one (its pads win). It is read when a project is opened. The
desktop app reads the same files. [tidal/proto/Moves.txt](../tidal/proto/Moves.txt)
has all 48 built-in moves and explains the format: copy it and change the lines
you like. A pad without a line keeps its built-in move.

```
column 8 "Echo"
fx1 "every 4 bars" = every 4
32 "echo 3" 0.125 time = echo 3 @ 0.7
9 "+12" 12 note step 12 = |+ n @
4 "rev" = rev
34 "900" 900 cutoff = # cutoff @
```

`note`, `instrument`, `fx1` and `fx2` lines are what those keys put around the
next moves, `every 4 (rev)`; `note "always" =` puts nothing. A pad's line is: the pad (1-48 from the top left), its name, the number the wheel starts
at, how it steps (a kind, and `step N` for an increment of your own: here
octaves), and the code with `@` where the number goes (`bd@3` stays
mini-notation). Every line is checked as the file loads, on a sample and a MIDI
track, with and without a "when". A line that doesn't fit is skipped and the
first one is reported with its number. A move only one kind of track can play is
left out on the other. Join two functions with a dot, not a `$`.

## Rules

- One move per column (another pad of the column replaces it), 6 at once.
  Later ones go further out.
- MIDI tracks leave out moves that are a `#` control (the Tracker's own effects).
- Echoes add `|< voices 2` / `3` while they play; keep writes `# voices`.
- Evaluating or silencing a track, hush and loading a project take its moves off.
- The change is heard 40 ms after the key.
- The code above the pads (here and in Time) has six lines, a line break in it is
  a space. Lines nobody needs go to the tracks with longer code; `...` is where
  code is left out, in front of the moves behind it.

## How it works

- `tidal/editor/perform.h`, `editor_perform.cpp` (the state, the moves' table
  `kPerfCell`, tap / hold / drop / keep), `MoveSet` = Moves.txt), `perform_view.cpp` (the picture, on a
  small canvas that the prototype and the device each implement).
- The editor sends one expression per kind of track with `silence` in the
  track's place: `EditorOutput::punch(slots, "rev $ ply 2 $ silence # cutoff
  900", from)`. `Scheduler::punch` puts the track's live expression there, in
  phase with what plays, and cuts the queue at the switch. A track with a
  switch still to come refuses; the editor tries again at its next poll. Real
  Tidal gets the whole statement instead.
- A drop passes the bar's cycle, so nothing depends on when the key arrived.

## Nesting and the stack

The evaluator recurses on the C stack, in the 32 KB between the heap and the
top of RAM. Measured with the ARM code in an emulator (the deepest of random
combinations; no hardware yet), bytes:

| | plain `s` + `n` pattern | `every`, `sometimes`, `stack` in it |
| :--- | ---: | ---: |
| no moves | 7,068 | 13,604 |
| 6 moves, always | 19,052 | 25,532 |
| 6 moves, each with a "when" | 26,116 | 33,148 |

So the evaluator checks a floor (`engineSetStackFloor`: the heap's end + 4 KB)
and fails with "nested too deeply" instead of crashing, for typed code too. A
punched track that fails plays its own code on, goes out and says so
(`Scheduler::takePunchFailed`). The arrays of `echo`, `iter` and `stack` are
now as large as the call needs (they took 3-5 KB each).

2026-12-30, after Am-En's d3 stopped (eight layers over `slice`): the big
locals went out of the frames every nested function has on the stack
(`query` / `queryMore`, `qNode` / `qMini`, `callLib` / `callLib1-3`, and
`qEvery` for `every` / `every'`). Bytes, ARM code in an emulator; the notes are
the same and slightly less code runs (up to 0.8 %):

| | before | after |
| :--- | ---: | ---: |
| `every` layer, not its cycle / its cycle (`hurry 2`) | 1,656 / 3,088 | 1,104 / 2,288 |
| `every'` layer, the same | 2,248 / 3,680 | 1,152 / 2,336 |
| `every (jux (rev . (# gain 0.6)))`, its cycle | 4,368 | 3,320 |
| a `# control` | 800 | 392 |
| Am-En d3 / AcidCycles d6, the deepest cycle of 1,024 | 34,992 / 37,048 | 22,448 / 24,504 |

About 28 KB is there for it on the Original. Keep locals (`Pat`, `Val`) out of
those frames: a new function with some gets a noinline member of its own.
The Mini's stack is a fixed region, 36 KB since then (it was 20 KB, with
nothing checking its floor).
