# Typing from a PC keyboard (TrackerHead)

A [TrackerHead](https://github.com/CyopStudio/TrackerHead) box connects a
Bluetooth keyboard to the Tracker's MIDI in jack or its USB port. While the Tidal editor is on
the screen its keys work like the Tracker's own controls; on other screens
they are dropped. Nothing has to be set in the Config menu.

## Keys

From the first key on, the keys type code as in the desktop app (free typing,
1.2): UPCOMING.md / the app's keymap describe the typing itself. The Tracker's
own controls keep working next to it.

| Key | Does |
| :--- | :--- |
| letters, digits, signs | type at the text cursor (`\` types `~`, Ctrl + `\` a <code>&#124;</code>) |
| Left / Right, Home / End | the text cursor; with Shift select, Ctrl + Left / Right by items |
| Up / Down | rows, then blocks; with Shift the jog wheel, with Ctrl the block above / below |
| PgUp / PgDn | the jog wheel (with Shift or Ctrl: Shift + jog) |
| Tab | takes the suggestion / next placeholder, else the next slot (Shift + Tab: the previous one) |
| Ctrl + Space | all that fits at the cursor |
| Ctrl + Enter, Ctrl + `.` | evaluate the block, hush |
| Ctrl + `1`-`8`, with Shift | go to d1-d8, m1-m8 |
| Alt + `1`-`8`, with Shift | mute / unmute d1-d8, m1-m8 |
| Ctrl + C / X / V / Z / S / A | copy, cut, paste, undo, save, select all |
| Ctrl + L / R / T / `/` | launch menu, cursor / tree mode, Tracker mode, the block's comment |
| F1-F8, F9-F12, Insert | Screen 1-8; Note, Instrument, FX1, FX2; Insert (with Shift: the Tracker's Shift) |

The numpad follows Num: lit, it types numbers and signs; off (at start), it is
the track pad, as in the desktop app:

| Numpad key | Does |
| :--- | :--- |
| `1`-`8` | go to d1-d8, with Ctrl m1-m8; with Alt mute / unmute them |
| `0`, `.` | Play, mute the block the cursor is in; with Ctrl: Insert, Delete |
| `+`, `-` | the jog wheel (with Shift or Ctrl: Shift + jog) |
| `/`, `*` | the previous, next page; with Ctrl the page's instrument bank (1.2) |
| Enter | Enter |

* **In a menu** typing filters it; Up / Down, PgUp / PgDn, Enter (OK), Esc
  (cancel), Backspace (the filter).
* **On the keyboard screen** (comments, names) the keys type. It has the
  letters, digits, space, `-`, `+` and `@`. Left / Right move the text cursor,
  Enter is OK, Esc is Cancel.
* While Pattern is held on the Tracker, typed keys do nothing.
* A firmware built with `-DTC_FREE_TYPING=0` has the keys of 1.1 instead (single
  letters are commands: `letterKey()` in typing.cpp).

## Notes from a MIDI keyboard

Notes that come in over USB, such as from a Bluetooth MIDI controller on the box, are
written into the code. They play nothing by themselves. On any channel, with the
text or tree cursor inside a `"..."`:

| Where | A key writes |
| :--- | :--- |
| `n`, `note`, `up` (also `n1`, `n2`) | its name: middle C (60) is `c5`, as in Tidal, black keys `cs ef fs af bf` |
| the steps of `scale "minor" "..."` | its step: with `"minor"`, E flat is `2`. A note outside the scale does nothing |
| a let that is only a `"..."` of numbers | its number, middle C is 0 |
| any other `"..."` (`s`, `every`, `cutoff` ...), or outside quotes | nothing |

They go in where the pads' numbers would: a selected step is replaced, then each
note is a new step. A key pressed while another is still down joins it in a chord:
`[c5, e5, g5]`, up to 8 notes. Like the pads' chords it adds `# voices` if needed.

`Editor::noteKeyDown()` (editor_pads.cpp) does this; `NoteQueue` brings the keys from the
audio interrupt, `updateNotes()` runs one edit per main-loop pass.

## Messages

MIDI channel 16, from the MIDI in jack or USB MIDI (CCs 20-22 on channel 16
are taken). Each message is
one key press; key repeat comes from the box.

| CC | Value |
| :--- | :--- |
| 20 | a character in ASCII (8 Backspace, 9 Tab, 13 Enter, 27 Esc, 127 Delete) |
| 21 | 1 Up, 2 Down, 3 Left, 4 Right, 5 Home, 6 End, 7 PgUp, 8 PgDn, 9 Insert, 16-27 F1-F12; the numpad with Num off: 32-41 = 0-9, 42 `.`, 43 `/`, 44 `*`, 45 `-`, 46 `+` |
| 22 | the modifiers held, sent when they change: 1 Ctrl + 2 Alt + 4 Meta + 8 Shift (characters have it resolved) |

TrackerHead's `firmware-plan.md` owns the mapping (tried on an Original Tracker
2026-12-27). These three CCs on channel 16 never reach the "CC
in" functions (volume envelope type, attack and decay); every other CC and
channel does.

## Code

* `tidal/editor/typing.*` (portable, `tidal/tests/test_typing.cpp`): the queue
  between the audio interrupt, which reads MIDI, and the main loop, and the
  table from keys to controls.
* `handleJackControlChange()` (core/source/mtMidi.cpp) hands the messages over.
* `updateTyping()` (core/tidal/tidal_editor.cpp) runs at most one edit per
  main-loop pass, only while the scheduler is 0.15 s ahead, as the jog wheel
  does. The queue holds 32 keys; more are dropped. The suggestions and
  Ctrl + Space's menu are searched a name at a time between passes
  (`Editor::offerMore()`): each name is up to seven trial edits.
