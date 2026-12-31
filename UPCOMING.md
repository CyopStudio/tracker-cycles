# Upcoming Changes (Unreleased)

Changes merged since the latest release. They are not in the release download yet; the build workflow publishes test builds for every push (see the Actions tab).

For what is in the current release, see [`CHANGELOG.md`](CHANGELOG.md).

---

### Bring your Tidal songs (1.2, on the computer)

- `apps/convert`: `tidal2tracker` turns `.tidal` files written for SuperDirt and
  the sample folders they use into projects: pages, instruments and all. A
  project per song, or several songs as pages of one (`--into`).
- Synths become MIDI blocks for the Tracker Synths engines on a Mini or
  Tracker+. Every note is compared with the original, and what can't be
  converted is listed. apps/convert/README.md has the details.
- In the desktop app: Ctrl+N opens a Tidal song as a new project, Ctrl+I imports
  one as new pages of the open project. The project's own pages, instruments and
  MIDI files stay as they are, and a sound it has already is used again.

### Config menu: perform mode and new projects (1.2)

- **Config > Perform** (Original Tracker): when Launch's Note / Instrument /
  FX1 / FX2 start a block (1 to 16 bars), what Time's do (loop, jump, a roll of
  1/4 to 1/64), how long a press on a Moves pad counts as held (0.2 to 0.8 s),
  and whether a whole page in Launch stops the other tracks.
- **Config > General > New project tempo** (60 to 200 BPM): a new project starts
  with that setcps line. At 138, Tidal's own tempo, there is no line, as before.
- **Config > MIDI devices**: every MIDI device file that is loaded, with its
  channel (CH1 to CH16) to change on the Tracker. The files stay as they are;
  the channels are kept in `/Tidal/Channels.txt`, for every project.
- Gone are 17 stock settings that did nothing here: Metronome, Recording options and
  threshold, Performance presets, Pattern divider / arrangement / top info,
  Pads preview, Note display, Numbering mode, Radio region, Notes in and its
  channel. Copy the new `System/Text/config_hints.txt` to the card for the
  descriptions.

### MIDI clock sync (1.2)

- **Clock in** and **Transport in** (Config > MIDI) work: the Tracker follows the tempo
  of an outside clock from USB or the MIDI jack, and its Start, Stop, Continue and
  song position. Start plays from the first bar on the clock's first pulse.
- What is queued already follows too, so a new tempo is heard at once. While a clock
  comes in, setcps and the pages' tempos wait; if it goes away the music plays on.
- **Clock sync correction** plays earlier or later than the clock.
- docs/tidal_midi_clock.md. Not tried on a Tracker Mini yet.

### Buttons that stopped working come back (1.2)

- One failed message to the chip that reads the buttons could leave every
  button dead while the wheel, sound and screen went on, sometimes until the
  USB cable was pulled (the power button doesn't cut the chip's power). The
  Tracker now notices and sets the chip up again within about a second, also
  at start-up. The pads have the same chip and the same fix.
- The Tracker Mini and Tracker+ have it too.

### Eight banks of instruments, loaded as you need them (1.2)

- A project has eight banks, A to H, of 48 instruments: 384 sounds. Only what
  plays and what the page you're on needs has to fit in the sample memory; the
  Tracker loads the rest from the card in the background while the music goes
  on. Old projects open as before, in bank A.
- **Hold Instrument**: Screen 1-8 pick the bank, in the code editor and on the
  sample screens. In the code each page remembers its bank; a pad pressed
  while holding puts that sound in and the page keeps its bank. A short press
  of Instrument does what it did, now when you let go.
- The wheel on a sound steps through the sounds of every bank, on from the one
  it's on.
- A block is grey until its samples are loaded and can't be played until then.
  Names the project doesn't have (or with no room beside what plays) are red,
  and are silent. Instrument on a missing one offers "Find kick...", which opens
  the Sample Loader in `/Instruments`, a folder on the card for sounds you
  share between projects.
- Sample Loader: dim names are only on the card (preview plays them all the
  same). A second `kick` becomes `kick2`. Renaming a sound changes it in the
  code of every page. Deleting says which pages use it.
- Desktop app: reads and saves the banks; Ctrl + numpad `/` and `*` change the
  page's bank, as on a keyboard at the TrackerHead box.
- docs/tidal_instruments.md has the details. Loading times on a real card are
  not measured yet.

### Long samples start on time while you scroll (1.2)

- A long one-shot plays from the SD card, and a slice of one is silent until its
  first read. That read waited for the screen, so scrolling or turning the
  wheel quickly cut the start off slices. The reads now go on in between.

### USB mirror: the code on a projector, notes to visuals (1.2, Original Tracker and desktop app)

- With a USB cable the desktop app shows the Tracker's code for an audience, with
  the cursor and the steps lighting up on their notes, and no menus:
  `tidal-desktop --tracker` opens a page that starts it, with its settings.
- What perform mode does to a track is in its code, marked by a colour.
- OSC sends every note as it sounds, a trigger and the last note for each track,
  the effects, the clock, the code, moves, buttons and the wheel, for
  TouchDesigner and other visuals. One value per message.
- Spout sends the same view as live video with a see-through background
  (Windows, also from WSL).
- "Steps light" and "OSC goes" make up for a slow projector or slow visuals.
- The desktop app does all of it for what it plays itself: Ctrl+Shift+E.
- docs/tidal_mirror.md. The Tracker Mini doesn't have it.

### Launch: play blocks from any page (1.2, Original Tracker and desktop app)

- A quick press of **Song** shows every page's blocks as pads, tracks across and
  pages down. Tap one and it plays from the next bar on, or the next 2, 4 or 8
  (Note, Instrument, FX1, FX2). Column 9 plays a whole page; Play switches at
  once, Delete cancels, Shift + pad stops a track, Rec shows m1-m8.
- 12 **snapshots** (Copy, then a pad on the right) keep what plays, the mutes
  and the moves until the project is closed.
- **Hold Song** for the launch menu, which a press opened before.
- docs/tidal_launch.md. The Tracker Mini doesn't have it.

### Time: hold a part of the bar (1.2, Original Tracker and desktop app)

- **Perform** again, on the Moves page, shows Time: four tracks as rows, the bar
  as eight pads, with the notes in them and a line where each track is.
- Hold a pad and that part repeats, hold two and everything between them does;
  let go and the track is back in time. **Note / Instrument / FX1 / FX2** make
  it a loop, a 1/16 or 1/32 roll (the wheel sets how long) or a jump.
- The last four pads of a row: half speed, double speed, freeze, reverse.
- Shift + pad stays on, Play puts everything back in time, Insert writes it into
  the code. MIDI tracks too.
- docs/tidal_time.md. The Tracker Mini doesn't have it.

### Perform mode: Moves (1.2, Original Tracker and desktop app)

- **Perform** turns the pads into 48 moves on the tracks that play: repeats,
  loops, speed, echoes, filters, crush and more. Tap a pad and the move stays
  on; hold it and it ends when you let go. The code itself doesn't change.
- **Screen 1-8** pick the tracks, **Note / Instrument / FX1 / FX2** when a move
  works (always, the last beat, every 4 bars, sometimes), the **wheel** how much.
- **Rec** makes the Screen keys mute; **Pattern** goes back to the code.
- **Shift + pad** prepares moves and **Play** drops them on the next bar.
  **Insert** keeps what you hear as a new block of code.
- **Your own moves**: `/Tidal/Moves.txt` on the card, or `Moves.txt` in a
  project's folder, one line per pad, and what Note / Instrument / FX1 / FX2 do. Start from tidal/proto/Moves.txt.
- On a keyboard: Ctrl+E, then the letter rows are the pads. Details:
  docs/tidal_perform.md. The Tracker Mini doesn't have it yet.
- Nested functions take about a third less memory, so blocks with many `every`,
  `every'`, `foldEvery` and `jux` layers play that stopped with "pattern nested
  too deeply" before. On the Mini too, which now also has more room for them.
- Code nested too deeply for the Tracker's memory now shows an error instead of
  risking a crash (on the Mini too), and `(0.25 <~) $ ...` and `(rev . fast 2) $ ...` play.

### `jux` in stereo (1.2, Original Tracker)

- Notes that sound together on a track each keep their own pan. The two copies of
  a `jux` came out on one side, both on the last one's. It needs `# voices 2`,
  or only one copy plays. The Mini has one voice per track, so not there.
- A note panned to one side no longer clicks on the other.

### Functions light up while they do something (1.2)

- `every`, `every'`, `whenmod`, `foldEvery`, `somecycles`, `someCyclesBy`,
  `while`, `within`, `within'`, `chunk` and `chunk'`: the word is lit while the
  change plays; the rest of the time the change itself, such as the `(fast 2)`
  of `every 4 (fast 2)`, is dimmed.
- `sometimes`, `often`, `rarely`, `sometimesBy` and the like: the word lights
  with each note it changes, and fades out.
- It follows the notes, so it is right inside `fast`, `jux` and other
  functions. Functions that are always on stay as they are. On the Tracker and
  in the desktop app with our engine (not with real Tidal).

### Tracker projects in the desktop app (1.2)

- The desktop app opens a Tracker project's folder, on the card or a copy
  (`apps/desktop/run.sh FOLDER`): its pages, lets, MIDI devices, templates and
  instruments. Saving writes only the files you changed, and asks first if
  one of them also changed in the folder meanwhile.
- `.pti` instruments play through SuperDirt with their own start / end, loops,
  slices, tuning, volume, pan, volume envelope and filter. Run the
  `tracker.scd` the app makes once in SuperCollider (apps/desktop/PLAN.md).
  Granular and wavetable instruments are silent on the PC for now.

### Free typing (1.2, desktop app first)

- In the desktop app the letters, digits and symbols type code into the line
  itself. The last version that is valid is what plays and what is saved, so
  the code is valid at every moment; a yellow bar at the left means the line
  isn't finished yet. **Esc** goes back to the last valid version. Play, or
  leaving the block, waits until the line is valid and says why (red bar).
- **Left / Right** go slot, item, slot. In a slot typing adds an item (its
  spaces come by themselves), on an item it replaces it. Never inside a word:
  a word is changed by typing over it. **Ctrl+Left / Right** go from item to
  item, **Home / End** to the ends of the row, **Up / Down** by the rows on
  screen, **Ctrl+Up / Down** by blocks.
- Left once more at the start of a line is on the block's `$`: what is typed
  there goes in front of everything, and `$` lists the functions for it.
- On an operator (`#`, `|+|` ...) the jog wheel goes through the others that
  fit and **Ctrl+Space** lists them, also in a change like `(|+ n 12)` (the
  wheel there works on the Tracker too).
- **Shift+Left / Right** select item by item (with Ctrl+A, Ctrl+C / X / V);
  `[`, `<`, `{`, `(` or `"` on a selection goes around it. **Shift+Up / Down** are
  the jog wheel.
- Suggestions show under the word: **Tab** takes one (Up / Down pick
  another). It arrives with its usual value selected: `fas` Tab `4` gives
  `fast 4 $`.
- **Ctrl+Space** lists everything that fits at the cursor. Typing filters
  any open menu, Backspace takes a letter off, Enter picks.
- **Placeholders**: a function goes in with its arguments filled in and dim,
  `off 0.25 (# crush 4) $`. Each one opens the choices for its type
  (Up / Down pick, Shift+Up / Down change it, typing replaces it) and **Tab**
  takes it and goes to the next. `fast 3` typed over a change gets its
  brackets. **Play** takes the suggestions that are left.
- The choices suit the function: `off` has note lengths from a half to a 32nd,
  dotted and triplets (`(1/12)  8th triplet`), `every` cycles, `euclid`
  steps, and so on. Each control has its own values (also after typing
  `# cutoff` Tab).
- A change is placeholders in turn: first what it does (`|+  control, number`,
  `#`, `fast  number`, `rev` ...), then the control, then its value.
- `range` suggests limits that suit the control (`cutoff (range 200 4000 sine)`)
  and offers the signals for its last argument.
- The menus name each function's arguments (`off  time, change`) instead of
  one example, and list a function whenever it fits.
- Also on the Tracker: `overlay`, `append`, `fastAppend`, `slowAppend`, `sew`,
  `wedge` and others that need a second pattern are now in the
  functions menu; they start with your first instrument.
- `[`, `<` or `{` in a pattern makes a group at once and the cursor holds the
  other bracket (solid orange): Left / Right take steps in and out.
- `|` and `,` after a step start a new layer: `s "bd | sd"` becomes
  `s "[bd | sd]"` (one of them each cycle), `n "0, 7"` a chord. After the
  closing quote `|+|`, `|+` and `+` are operators.
- `--keyboard us` reads the keys as a US keyboard whatever layout the system
  uses (remembered; `--keyboard os` goes back).
- The **numpad**: 1-8 go to d1-d8 (Ctrl: m1-m8, with Alt held they mute), `+` / `-`
  are the jog wheel, `/` and `*` the previous / next page, 0 plays and `.`
  mutes the current block. Ctrl+0 is Insert and Ctrl+. is Delete, for keyboards
  with those only on the numpad. **Num** switches it to typing numbers and back.
- The screen buttons' labels show their Shift functions while Shift is held.
- A US keyboard under the UK layout has no `|` key: Shift+\` types it there,
  and Shift+3 (£) types `#`. Ctrl+\ types `|` on any layout, and `\` types
  `~`, for small keyboards without a `` ` ~ `` key.
- **Ctrl+Enter** plays. **Ctrl+Shift+Space** switches the keys between typing
  and the pads by position; as pads, Space plays as before.

### Beat Slice instruments from the Sample Loader

- With the SD card list active, **Select** replaces the greyed-out Rename:
  it marks the file under the cursor, and small numbers show the order.
  Marked files stay marked while you move, also into other folders, so one
  instrument can take files from several folders. A `*` shows the folders
  with marked files inside (on `/..`: marked files elsewhere). **Unselect**
  on a marked file removes its mark and the later numbers move up.
  Shift + Up/Down still selects a run of files (and adds to the marks).
- While files are selected, Delete unused is **Clear selection**.
- With two or more files selected, **Import becomes Beat Slice**: the WAV
  files are joined in the order of their numbers into one instrument in the
  current slot, a slice per file (up to 48), named after the first file's folder:
  `s "kit:3"` plays its fourth file. Add / Add next import the marked files
  as separate instruments, in the same order.
- This replaces the Tidal folders menu (Shift+Smp Load; Shift+Menu on the
  Mini). Files can now be in any folder, not only `/Tidal/<name>/`.
- Test build RC3 works on a Tracker (user, 2026-12-27).

### Tracker Mini (feature/mini, device testing: RC1-RC5)

- The Tidal editor firmware now builds for the Tracker Mini (`make mini`).
  The Mini plays one note at a time per track for now (`# voices` plays as 1).
- Mini controls: Fn1-4 = Pattern / Song / File / Config, Menu = the module
  menu, Middle = OK / chord menu (Shift: status),
  +-1 / +-10 = jog. **Shift+Note** turns the screen keys into note entry:
  8 pads of a window, Left / Right move it 1, Up / Down an octave (or 8
  instruments). Hold Fn1 and press a screen key to mute a track.
  Details: docs/tidal_mini.md.
- Numbers showed as "1d" on the Mini (its printf has no 64-bit integers):
  the code view writes digits itself now.
- Insert on a dN: the screen keys become d1-d8 for a new block (Shift+Insert
  d9-d16). Note entry in an `s` pattern lists only loaded instruments.
  Instrument on a sample name opens the sample menu (both models).
- **Open bug (parked):** `d1 $ splice 4 "0 1 2 3" $ s "amen_brother"`
  as a project's code stops the Mini during the boot's code load (RC2
  hung at 100%, RC3+ power off). The Mini now sets such code aside (Workspace/crash.tidal)
  and boots empty; the cause isn't found yet (docs/tidal_mini.md, "Boot
  diagnostics").

### Free typing on the Tracker's Bluetooth keyboard

- A TrackerHead box's keyboard types code as in the desktop app: text cursor,
  suggestions under the word, placeholders, Ctrl+Space, filtering menus
  (docs/tidal_typing.md). Single letters are no commands any more; they moved
  to Ctrl. Needs TrackerHead firmware with Insert and Shift (2026-12-29) for
  those two keys; an older box types too.
- Backspace / Delete on a quote of an empty `""` takes both quotes.
- Ctrl+Space on a function swaps the whole of it: first the wheel's names, in
  the wheel's order and on the current one (they keep its arguments), then all
  else that works there, with arguments of its own as placeholders. The pattern
  it works on stays. On a `(`: the function in it.
- The wheel's list of functions takes half the trials.
- Ctrl+Space's menu opens at once and fills in; finding that nothing fits no
  longer holds up the player.
- Suggestions are searched in small steps between the player's work, and names
  of the same type as one tried before are tried once (a third fewer trials).
- The desktop app plays with our own engine by default, as the Tracker does,
  with the steps that sound lit up; real Tidal is `--backend tidal`. Lets work
  with our engine there, and what it can't play is said on the status line.
- The box's numpad: Num off, tracks as on the PC (1-8 go to d1-d8, 0 plays, `.`
  mutes, + and - turn the wheel, / and * change page); Num on, numbers. Needs
  the TrackerHead firmware that sends it.
- Desktop: Ctrl+1-8 go to d1-d8, Ctrl+Shift+1-8 to m1-m8, as on the Tracker.

### Slice patterns light up (1.2)

- The numbers that pick the pieces light as each piece plays: `slice` and
  `splice` (`slice 8 "0 [2 3]"`, and a patterned count, `"<4 8>"`), `bite`,
  `chew` and `squeeze`. A function inside them (`slice 8 (every 2 rev "0 2")`)
  lights too. On the Tracker and in the desktop app, also when it shows what
  the Tracker plays.

### Flash room on the Original Tracker

- The five built-in fonts are packed tighter (deflate, `util/pack_fonts.py`,
  unpacked by `core/libs/NewDisplay/Inflate.cpp`): 14 KB instead of 36 KB, the
  same pixels.
- The flash reserved for TrackerHead (`TC_FLASH_RESERVE`) goes from 16 KB to
  4 KB: its typing receiver is in the firmware since 1.1, only the encoders are
  still to come.

- The Sample Loader, the popups and the file manager's steps are built for size:
  6 KB less.

### Fixed: a project that can't be opened no longer mixes two projects (1.2)

- The Tracker checks a project's `project.mt` before it lets go of the one that is
  open. If it is missing or damaged, a message says so and nothing changes. Before,
  the old code stayed on screen under the new project's name, with no message, and
  a save wrote it over the new project and deleted its instruments.
- If the card fails later on, you get a message and a new, empty project.

### Fixed: the sample menu left out instruments past the 40th (1.2)

- Instrument on a sample name lists each instrument once, so all 48 are in
  the menu. It had four lines for each (`kick`, `kick:1`, `kick:2`, `kick:3`)
  and room for 160.
- Slices are reached another way: `# n 2`, or Shift + jog on the name
  (`kick:2`). On the Mini: hold Shift+Instrument and press + / - (10 slices
  at a time with +10 / -10). Shift with + / - is still the master volume.

### Fixed: `slid` with a short `legato` (1.2)

A MIDI step with `slid 1` now lasts until the next note, also in a line with `# legato 0.6`, so it slides. Steps without a slide keep their short length.

### Fixed: functions missing from the menus on MIDI blocks (was planned as 1.1.1)

`off`, `echoWith`, `fix`, `unfix` and `contrast` are now in the function menus of MIDI blocks (m1-m8). They always worked there, but their ready-made arguments used `crush` or `speed`, which only sample tracks play, so the menus left them out. MIDI blocks now get arguments that work there, such as `off 0.25 (|+ n 12)`. Sample blocks are unchanged.
