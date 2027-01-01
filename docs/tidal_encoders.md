# Encoders in code

Eight endless encoders with push buttons (a [TrackerHead](https://github.com/CyopStudio/TrackerHead)
box, or anything that sends the messages below) set numbers in the code while it
plays, without Play:

```haskell
d1 $ ply E1(4) $ s "bd*4" # cutoff E2(1200)
```

`E1(4)` is encoder 1, standing at 4. The number in the brackets follows the
knob, and the whole of it has its own colour (pink). The value belongs to the
encoder, not to the code: `E1` in two places is one knob.

## Assigning (learn)

| | |
| :--- | :--- |
| Push, with the cursor on a number | the encoder takes the number's place and starts at its value. Was it somewhere else, its last value stays there as a plain number, in the code and in what plays. Undo takes all of it back in one step |
| Push, anywhere else | the start value (the number it replaced), push again: back to where it was turned |
| Turn | the value; heard with the next notes, about 40 ms later. Control messages of MIDI blocks go out at once |
| Turn while pushed | fine steps (this never counts as a push) |
| Shift + push, on the encoder's own `E1(4)` | a plain number again |
| Shift + push, on a number or another encoder | assigned here as well: it keeps its other places, and its value |

* A number is `4`, `(-2)` or a string with nothing else in it (`"0.3"`). One
  step of a longer string (`"bd*4"`, `"<1 2>"`) can't be an encoder yet.
* If the block was playing as it is on the screen, the new code plays at once.
  If it had edits that weren't played yet, it waits for Play.
* Learning needs the code on the screen, without a menu, a keyboard screen or
  Perform mode over it. Anywhere else a push is start value and back.
* Only the open page's code can be changed: an `E1` on another page stays there.
* Shift is the Tracker's own, or the keyboard's.

`E1` can also be picked from the menu of what fits (Replace), or typed (desktop
app, Bluetooth keyboard): `E1` or `E1(4)`. Typing another number in the brackets
sets the encoder.

## What a turn means

The function the encoder is an argument of says how far it goes and how big a
click is. `scaleDef` and `kOwners` in tidal/core/encoders.cpp are the tables.

| In | From .. to | A click (a fine step) |
| :--- | :--- | :--- |
| `ply`, `whenmod`, other whole numbers | 1 .. 8 | 1 |
| `every` | 0 .. 8 | 1 |
| `segment`, the second number of `euclid` | 1 .. 16 | 1 |
| `fast`, `slow`, `hurry` | 1/4, 1/2, 3/4, 1, 3/2, 2, 3, 4 | the next one |
| `cutoff`, `hpf`, `bandf` | 20 Hz .. 17 kHz | a semitone (1/5) |
| `gain` | 0 .. 1.5 | 0.05 (0.01) |
| `room`, `pan`, `shape` and most others | 0 .. 1 | 0.05 (0.01) |
| `note`, `up` | -12 .. 12 | 1 |
| `n` | 0 .. 15 | 1 |
| `ccv`, `ccn` | 0 .. 127 | 1 |
| `midibend` | -8192 .. 8192 | 256 |
| a MIDI device's parameter | as in its file | a 20th, or 1 |
| `range lo hi E1`, sums | 0 .. 1 as it is; the click is 1 when lo and hi are whole | |

A number outside that (`speed 3`, `ply 12`) gets its own range when it is
learned: from 0 to the next of 1, 2, 3, 5, 10, 20, ... with some room
(`speed 3`: 0 .. 5), both ways from 0 for a negative one. Turning quickly takes
bigger steps on long ranges. Whole-number functions round what comes out of
`range` and sums.

## Saving

The positions are saved with the project, in the lets' file (or the .tidal file),
as a comment:

```haskell
-- encoders: 1=0.5714/0.1429 3=~0.13
```

That is the position 0..1, `/` the start value, `~` = at the start value now, and
`r12:0:5` a range of its own. Without that line the values in the code count
(`E1(4)`), else the defaults.

Real Tidal has no `E1`: the desktop app sends it numbers, and the block again
when an encoder moved (at most 5 times a second).

## Messages (DRAFT)

MIDI channel 16, from the MIDI in jack or USB. TrackerHead's `firmware-plan.md`
owns the mapping; these numbers are a proposal until they have been tried on the
hardware.

| CC | Value |
| :--- | :--- |
| 102-109 | encoder 1-8 turned: 64 + clicks (65 = one clockwise, 63 = one back) |
| 110-117 | encoder 1-8 pushed: 127 down, 0 up |

They work on every screen; the box sends clicks, the Tracker keeps the value.

## How it works

* `gEncoders` (tidal/core/encoders.*) has the positions. The tree has an encoder
  as a library function, `E1`..`E8`; the renderer adds the value. At evaluate each
  one gets its scale (`encoderAnnotate`), and the engine reads the position when it
  queries.
* A turn: the slots that use it are queried again from 40 ms ahead
  (`Scheduler::requery`), at most 20 times a second, less often when the main loop
  is busy. MIDI blocks also get their control messages at once (`sendControls`), at
  most 33 times a second, and once more after the notes that were on their way.
* Learn: `Editor::encoderHere` (tidal/editor/editor_encoders.cpp);
  `Scheduler::encoderFreeze` turns the encoder into a number in what plays.

## Trying it without the box

Desktop app: Ctrl + F1-F8 push encoder 1-8 (with Shift: Shift + push), Ctrl + the
mouse wheel turns the encoder at the cursor, else the one pushed last (Shift too:
fine steps). Prototype: the key tokens `enc1:push`, `enc1:shift`, `enc1:+3`,
`enc1:-2f` (fine).

Not built yet: encoders on steps inside a longer string.
