# Typing from a PC keyboard (TrackerHead)

A [TrackerHead](https://github.com/CyopStudio/TrackerHead) box connects a
Bluetooth keyboard to the Tracker's MIDI in jack. While the Tidal editor is on
the screen its keys work like the Tracker's own controls; on other screens
they are dropped. Nothing has to be set in the Config menu.

## Keys

| Key | Does |
| :--- | :--- |
| arrows | the arrows |
| Ctrl + arrows | Shift + arrows (Up / Down: the previous / next block, Left / Right: select steps) |
| `+` `=` / `-`, PgUp / PgDn | the jog wheel, one step up / down (Ctrl + PgUp / PgDn: Shift + jog) |
| Ctrl + Enter, `e` | evaluate the block (Shift + `e`: silence it) |
| `h`, Ctrl + `.` | hush |
| `1`-`8`, Ctrl + `1`-`8` | go to d1-d8, m1-m8 |
| Alt + `1`-`8` | mute / unmute d1-d8 (with Ctrl: m1-m8) |
| Tab / Ctrl + Tab | next / previous slot |
| `$` `#` `[` `<` `{` `(` <code>&#124;</code> | Screen 1-7 |
| `*` `/` `!` `@` `,` `"` `?` | Shift + Screen 1-7 |
| `~` | a rest, where the pads enter numbers |
| F1-F8, Ctrl + F1-F8 | Screen 1-8, Shift + Screen 1-8 |
| Home | the block's top |
| Backspace / Delete, `x` | delete the token to the left (tree mode: delete) / the one at the cursor |
| Ctrl + C / V / Z / S, `z` | copy, paste, undo, save, undo |
| `n` `s` `f` `c` `l` `i` | Note, Instrument, FX1, FX2, Song (launch menu), Insert; capitals: with Shift |
| `m` | cursor mode / tree mode |
| `t` | Tracker mode on / off |
| `p` | the block's comment |

* **In a menu** only the arrows, `+` `-`, PgUp / PgDn, Enter or Space (OK), Esc
  (cancel) and F1 / F8 do something.
* **On the keyboard screen** (comments, names) the keys type. It has the
  letters, digits, space, `-`, `+` and `@`. Left / Right move the text cursor,
  Enter is OK, Esc is Cancel.
* While Pattern is held on the Tracker, typed keys do nothing.
* The keys are those of the prototype window (tidal/README.md), plus the ones a
  MIDI message can carry: it has no key releases, so muting is Alt + digit, and
  no Shift for the arrows and F keys, so Ctrl stands in for it there.

## Messages

MIDI channel 16, MIDI in jack only (USB MIDI is left alone). Each message is
one key press; key repeat comes from the box.

| CC | Value |
| :--- | :--- |
| 20 | a character in ASCII (8 Backspace, 9 Tab, 13 Enter, 27 Esc, 127 Delete) |
| 21 | 1 Up, 2 Down, 3 Left, 4 Right, 5 Home, 6 End, 7 PgUp, 8 PgDn, 16-27 F1-F12 |
| 22 | the modifiers held, sent when they change: 1 Ctrl + 2 Alt + 4 Meta |

The mapping is a draft until it has been tried on a Tracker; TrackerHead's
`firmware-plan.md` owns it. These three CCs on channel 16 never reach the "CC
in" functions (volume envelope type, attack and decay); every other CC and
channel does.

## Code

* `tidal/editor/typing.*` (portable, `tidal/tests/test_typing.cpp`): the queue
  between the audio interrupt, which reads MIDI, and the main loop, and the
  table from keys to controls.
* `handleJackControlChange()` (core/source/mtMidi.cpp) hands the messages over.
* `updateTyping()` (core/tidal/tidal_editor.cpp) runs at most one edit per
  main-loop pass, only while the scheduler is 0.15 s ahead, as the jog wheel
  does. The queue holds 32 keys; more are dropped.
