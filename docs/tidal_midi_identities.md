# MIDI identities: file format (draft)

Status (2026-12-16): built: the **loader** (shared `/Tidal/Midi/` + the project's `Midi/`, section 2) (tidal/core/midi_ident.*, device
glue core/tidal/tidal_midi.*), **`s` -> channel**, **named parameters**, **`drum`** and **`n1` / `n2`**:
files load with the project and show on the status screen (Shift+Master);
`s` on a MIDI block picks the identity's channel; its parameters send
their CCs; Instrument / pads / menus offer the identities and parameters
on MIDI blocks (prototype: `--midi proto/Midi` as the shared folder,
`--project-midi DIR` as the project's). `preset` is parked
(user, 2026-12-15). The user's rig:
tidal/proto/Midi/*.txt (also the loader's test files). The decisions behind
the format are in docs/feature_request.md #2.

A MIDI identity describes one hardware device: its channel(s), whether it
is mono / poly / a drum machine, named CC parameters, presets and drum
sound names. Identities are written on a PC and read when a project loads.
On the device only their channel can be changed (Config > MIDI devices,
section 2).

## 1. In the code

```haskell
m1 $ n "0 3 7" # s "nymphes" # cutoff 0.4      -- identity picks the channel
m2 $ drum "bd ~ sd bd, ch*8" # s "tanzbar"     -- drum names -> note numbers
m3 $ n1 "0 3 5" # n2 "0 7" # s "mono" # preset "bass1"
m4 $ n "0" # s "td3" # midichan 9              -- explicit midichan still wins
```

- `s "<name>"` on a MIDI block (m1-m8) selects the identity. It sets the
  channel the way `# midichan` does. An explicit `# midichan` overrides it.
- With no `s`, or `s "midi"` (SuperDirt's MIDI target), the block plays on
  its slot's default channel (m1 = 1 ... m8 = 8), as before.
- An `s` no identity has: the note is skipped and the status screen warns
  "no MIDI identity named 'x'" (as an unknown sample on a sample block).
- `s` can be patterned (`s "<td3 mb33>"`): each note goes to its own
  identity's channel.
- Editor: Instrument on a MIDI block jumps to its `s` pattern (an empty
  slot starts `n "0" # s "<first identity>"`); there the pads are the
  identities in load order (the status screen's list), and the `#` menu
  offers `# s "<first identity>"`.
- Named parameters (`cutoff`, `bddecay` ...) are controls on MIDI blocks:
  each note sends the CCs of the parameters its identity has (value scaled
  by the cc line's LO HI, on its channel: `chan b` on the second), before
  the note-on; at most 8 per note (kMaxParamCcs). A parameter the event's
  identity doesn't have is ignored. Without `n` / `note`
  (`m2 $ bddecay "20 90" # s "tanzbar"`) only the CCs are sent.
- How: when a project loads, every identity's parameter names are
  registered as extra controls (library.h libAddDeviceParam: type Pat
  Double, ids after the function table, up to 192 names; a name that is
  already a Tidal control, like `cutoff`, stays one and is only marked).
  So the identities load **before** the code is parsed. Tracker mode
  allows them on MIDI blocks only (a Tidal control a device names, like
  `cutoff`, keeps its sample meaning on d1-d8).
- Editor: on a MIDI block whose `s` names a device, FX2 lists that
  device's parameters (plus `gain` / `amp`) and the `#` menu adds them;
  the default value is the middle of the parameter's range (`64` for
  0..127). A MIDI block without a device offers none.
- `drum "bd sn"` (Tracker Cycles' own control; boot.ghci `pS "drum"`):
  each name is the block's drum machine's note (`drum bd 36` lines);
  `bd:2` or `# n 2` adds to it. A name the device doesn't have, a device
  that isn't `type drum`, or no `s`: the note is skipped and the status
  screen warns "no drum sound 'x' on this block's device". `n` without
  `drum` still plays raw notes. MIDI blocks only (Tracker mode).
- Editor: Instrument on a drum machine's block jumps to its (first) `drum`
  pattern (adds `# drum "<first sound>"`); the pads there are its sounds
  in file order. Shift+Instrument goes to the next `s` / `drum` pattern:
  each voice of a stack in turn, then the `s` pattern (pads: devices),
  then round again.
- Drum stacks (sequencing): `stack [drum "bd*4", drum "~ sn", drum
  "ch*8"] # s "drumbrute"` (Tidal's own stack; every voice goes to the
  device in `s`). In a `drum` pattern the Instrument menu has "+ drum
  voice (stack)": the voice becomes a stack of two, or the stack gets one
  more (the device's next sound), and the cursor goes to the new voice.
  Voices the editor adds sit on their own lines; the file keeps that
  (a list element after a line break keeps kBreak, parse.cpp / render.cpp). An empty MIDI slot whose first device is a drum machine
  starts `drum "<first sound>" # s "<device>"`. The `#` menu offers
  `# drum "<first sound>"` on a drum machine's block only.
- Not real Tidal: GHCi needs `let bddecay = pF "bddecay"` etc. (the
  prototype's GHCi backend doesn't define them yet).
- `drum "..."`: drum sound names from the identity's drum map.
- `preset "name"`: sends the preset's CC values once when the value
  changes (section 5).
- `n1` / `n2`: only for identities with two channels (section 4).

## 2. Files

- Location: one file per device, in two places (user, 2026-12-16, after
  MIDI RC7):
  - `/Tidal/Midi/*.txt` on the SD card: the shared rig, used by every
    project (and by a new, never-saved one).
  - `<project folder>/Midi/*.txt`: the project's own. A file whose `name`
    a shared one has replaces it for this project, in the same place in
    the list (so the pads keep their order); other names are added after
    the shared ones. A project file with an error leaves the shared one
    in use (the error is still shown).
  Both are read when a project loads. The file name doesn't matter; the
  `name` line does. The status screen marks the project's own with `*`
  (`mono* (3,4)`). Two files with one name in the same place are an
  error, as before.
- **Config > MIDI devices** lists the channels, CH1 to CH16, and picks the
  device on each (user, 2026-12-31). The files aren't touched:
  `/Tidal/Channels.txt` keeps a line per channel that was set (`05 td3`), read
  after the files, for every project. A device is on one channel: put on
  another, it leaves the old one. A device on no line (never set, replaced by
  another, or `-` picked) plays on its file's channel, and the list shows it
  there. A two-channel device's second channel moves by as much as the first
  (3 4 put on 5: 5 6; past 16 it goes on at 1) and shows its name too.
  `# midichan` still wins. Notes already queued (up to 0.25 s) keep the old
  channel.
- Plain text, UTF-8 / ASCII, one statement per line, words separated by
  spaces or tabs. Upper / lower case matter in names (Tidal is case
  sensitive); keywords are lower case.
- `--` starts a comment, to the end of the line (as in .tidal files).
  Blank lines are ignored.
- Errors are reported as `Midi/mono.txt:12: unknown keyword 'chanel'`
  on the message line (the first one) and on the status screen. A file
  with errors is skipped as a whole; the other identities still load.
- Numbers are `[-]digits[.digits]` (no exponents); lines are at most 160
  characters, 8 words.

## 3. Statements

| Statement | Meaning | Required |
| :--- | :--- | :--- |
| `name NAME` | the name used in `s "NAME"` | yes, first statement |
| `type mono \| poly \| drum` | see below (default `poly`) | no |
| `channel A [B]` | MIDI channel(s), 1-16. Two channels enable `n1` / `n2` | yes |
| `cc PARAM NUMBER [LO HI] [chan b]` | named parameter on CC NUMBER (0-127). Values LO..HI are scaled to 0..127 (default `0 127`: values are sent as they are). `chan b`: sent on the identity's second channel (default `chan a`, the first) | no |
| `drum SOUND NOTE` | drum name -> MIDI note number (0-127), for `drum "..."` | `type drum` only |
| `preset NAME` ... `end` | a preset: the lines between are `PARAM VALUE` (on its cc line's channel), `cc NUMBER VALUE [chan b]` or `program NUMBER` (channel A) | no |

Names (identity, parameters, drum sounds, presets): letters, digits and
`_`, starting with a letter, at most 15 characters (the Program's string
limit), so they are valid mini-notation words and Haskell identifiers.

`type`:
- `poly`: chords allowed (chord menu, held pads, `n "c'maj"`).
- `mono`: the editor doesn't offer chords on this identity's blocks
  (`n "c'maj"` typed in a file still loads; the synth decides what it plays).
- `drum`: enables `drum "..."` and puts the drum names on the pads in a
  `drum` pattern. `n` still works (raw note numbers).

Parameter names:
- Reserved (an error): `s`, `n`, `note`, `n1`, `n2`, `drum`, `preset`,
  `velocity`, `amp`, `legato`, `sustain`, `midichan`, `ccn`, `ccv`,
  `midibend`, `miditouch`, `progNum`, `oct`, `acc`, `slid`, `time`, and
  the Tidal function names.
- Allowed: names of sample-only controls (`cutoff`, `resonance`, `room`
  ...). On a MIDI block, `cutoff` then means the identity's CC; on sample
  blocks it stays the Tracker filter. This keeps the familiar names.
- Different identities may use the same name on different CC numbers
  (`cutoff` = 74 on one, 23 on another); the event's identity decides.
  A parameter the event's identity doesn't define is skipped, with a
  warning in the info box.

## 4. Two channels (`n1` / `n2`)

```
name    mono
type    mono
channel 3 4        -- a = 3 (n1), b = 4 (n2)
cc wave1 80        -- osc 1's parameters: channel a
cc wave2 81 chan b -- osc 2's parameters: channel b
```

When a block on a two-channel identity is evaluated it is split:
- the block you see plays `n1` as `n` on channel A, and sends every CC
  and preset (each CC on its cc line's channel: `chan b` ones go to B);
- a hidden copy plays `n2` as `n` on channel B, notes only (CCs, presets,
  program changes and bends removed, so nothing is sent twice). It keeps
  the functions in front (`every 2 rev $ ...`) and the note controls
  (velocity, legato, `acc`, `slid`, `time`).

Each half keeps its own rhythm (`n2` is not structured by `n1`). Mute,
solo, silence and hush act on both halves. `n1` or `n2` alone plays only
that half; a plain `n` counts as `n1`.

How (built 2026-12-15, tidal/core/split.*): `n1` / `n2` are Tracker
Cycles' own Note controls (boot.ghci `pN`). Scheduler::evaluate turns the
live copy of a block that uses `n2` into `stack [<without n2>, <without
n1>]` in the same slot (no hidden slot): taking a control out of an
operator leaves the other operand, out of a list leaves the other
elements. The mapper sends an event with `n2` (and no `n1`) to the
identity's second channel, notes only (no CCs, bend, program, touch;
`midichan` ignored); n2 on a one-channel device is skipped with a status
warning. Tracker mode refuses an `n1` / `n2` evaluate couldn't take out
(the whole block, or inside a function argument like `(fast 2 $ n2 ..)`).
Highlights map each half to its own steps (splitAtomOrder). Editor: on a
two-channel device's block, Note goes to `n1` (or a plain `n`), again to
`n2` (adding `# n2 "0"`), and round; the `#` menu offers `n1` / `n2` only
there. Jog: device parameters step plainly (not the Hz ladder).

## 5. Presets

```
preset bass1
  cutoff  40
  reso    90
  cc 20   127      -- a raw CC without a name
  program 12       -- program change (1-128)
end
```

- `# preset "bass1"` sends the preset when the block's value changes
  (including the first time after evaluate). `preset "<bass1 lead>"`
  switches every cycle.
- Sending: before the first note that uses the new preset, in the gap
  after the previous note on that identity, spread over several audio
  blocks. A 5-pin MIDI CC takes ~0.6-1 ms (20 CCs ≈ 13-20 ms), so a
  burst at note time would delay every note on the port.
- A preset's values in the identity's parameter terms use its `LO HI`
  scaling.

## 5b. Parameters on time (`tidal/core/param_ccs.h`)

A CC takes ~1 ms on the MIDI Out jack. Up to 1.2.0 every note had all of its
parameters right in front of it: in Am-En (8 on `m4`, 2 on each note of `m7`'s
chords) notes came 10.2 ms late on average, 24 ms at worst. Now 2.0 and 8.6 ms
(tests/test_param_ccs.cpp, a simulated cable; `TC_SHOW_MIDI=1` prints it).
What is left is the notes themselves: a chord's note-offs and note-ons.

- The values sent last are kept per channel and CC number; only others are sent.
- `Scheduler::announce` gives a MIDI slot's next note to `Voice::ahead` 1 to 5
  blocks (2.9 ms each) early, by how many messages it has. The CCs go out then.
- One unchanged CC goes with them, a different one each time, for a knob that
  was turned on the device or a device switched on later.
- Hush, and a program change on that channel, forget the values. A note with
  `progNum` isn't sent ahead: program, parameters, note, as before.
- `ccn` / `ccv`, bend and aftertouch go out with the note, always.

## 6. Limits (fixed pools, no heap)

| What | Limit |
| :--- | ---: |
| identities per project (shared + the project's own) | 16 |
| parameters per identity | 64 |
| drum sounds per identity | 32 |
| presets per identity | 32 |
| values in all presets of a project | 2048 |

About 54 KB of SDRAM in all (raw storage + placement-new, as the other
SDRAM objects). Flash: ~5.6 KB (the parser at -Os, it runs once per
project load).

## 7. Examples

CC numbers below are **placeholders**: take the real ones from each
device's MIDI implementation chart.

`Midi/mono.txt`:
```
-- Novation MonoStation: oscillators on two channels
name    mono
type    mono
channel 3 4
cc cutoff  74
cc reso    71
cc drive   21
cc env     22  0 1      -- write 0 .. 1 in code, sent as 0 .. 127

preset bass1
  cutoff 40
  reso   90
  env    0.6
end
```

`Midi/tanzbar.txt`:
```
-- Tanzbar Lite (placeholder notes)
name    tanzbar
type    drum
channel 10
drum bd 36
drum sd 38
drum cp 39
drum ch 42
drum oh 46
cc bddecay 20
```

`Midi/nymphes.txt`:
```
name    nymphes
type    poly
channel 5
cc cutoff 74
cc reso   71
```

## 8. Open questions

1. Value types: only numbers for now. Named switch positions
   (`# wave "saw"` -> CC value) could come later as `cc wave 20 saw=0 sq=127`.
2. 14-bit CCs / NRPN: not in this version.
3. Per-sound channels on a drum machine (`drum bd 36 ch 11`)? Not needed
   for the rig as listed; easy to add.
4. A shared rig folder: built (`/Tidal/Midi/`, section 2), project files
   override it by name.
5. Prototype / GHCi: the prototype would define the parameter names
   (`cutoff = pF "cutoff"` ...) and do the `n1` / `n2` split itself.
