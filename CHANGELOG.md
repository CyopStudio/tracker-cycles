# Changelog

Notable changes to **Tracker Cycles**, TidalCycles-style live coding for the Original Polyend Tracker (MK66). Tracker Cycles is a fork of [Polyend Tracker Community Edition (CE)](https://github.com/polyend/tracker-ce); for the changes in CE itself, see its own changelog.

---

## [1.2.0]

**The SD card needs the new `System` folder** from the release: the descriptions of the new Config settings are in it.

### Perform mode: Moves (Original Tracker and desktop app)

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

### Time: hold a part of the bar (Original Tracker and desktop app)

- **Perform** again, on the Moves page, shows Time: four tracks as rows, the bar
  as eight pads, with the notes in them and a line where each track is.
- Hold a pad and that part repeats, hold two and everything between them does;
  let go and the track is back in time. **Note / Instrument / FX1 / FX2** make
  it a loop, a 1/16 or 1/32 roll (the wheel sets how long) or a jump.
- The last four pads of a row: half speed, double speed, freeze, reverse.
- Shift + pad stays on, Play puts everything back in time, Insert writes it into
  the code. MIDI tracks too.
- docs/tidal_time.md. The Tracker Mini doesn't have it.

### Launch: play blocks from any page (Original Tracker and desktop app)

- A quick press of **Song** shows every page's blocks as pads, tracks across and
  pages down. Tap one and it plays from the next bar on, or the next 2, 4 or 8
  (Note, Instrument, FX1, FX2). Column 9 plays a whole page; Play switches at
  once, Delete cancels, Shift + pad stops a track, Rec shows m1-m8.
- 12 **snapshots** (Copy, then a pad on the right) keep what plays, the mutes
  and the moves until the project is closed.
- **Hold Song** for the launch menu, which a press opened before.
- docs/tidal_launch.md. The Tracker Mini doesn't have it.

### Eight banks of instruments, loaded as you need them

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
- docs/tidal_instruments.md has the details.

### USB mirror: the code on a projector, notes to visuals (Original Tracker and desktop app)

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

### Functions light up while they do something

- `every`, `every'`, `whenmod`, `foldEvery`, `somecycles`, `someCyclesBy`,
  `while`, `within`, `within'`, `chunk` and `chunk'`: the word is lit while the
  change plays; the rest of the time the change itself, such as the `(fast 2)`
  of `every 4 (fast 2)`, is dimmed.
- `sometimes`, `often`, `rarely`, `sometimesBy` and the like: the word lights
  with each note it changes, and fades out.
- It follows the notes, so it is right inside `fast`, `jux` and other
  functions. Functions that are always on stay as they are. On the Tracker and
  in the desktop app with our engine (not with real Tidal).

### Slice patterns light up

- The numbers that pick the pieces light as each piece plays: `slice` and
  `splice` (`slice 8 "0 [2 3]"`, and a patterned count, `"<4 8>"`), `bite`,
  `chew` and `squeeze`. A function inside them (`slice 8 (every 2 rev "0 2")`)
  lights too. On the Tracker and in the desktop app, also when it shows what
  the Tracker plays.

### MIDI clock sync

- **Clock in** and **Transport in** (Config > MIDI) work: the Tracker follows the tempo
  of an outside clock from USB or the MIDI jack, and its Start, Stop, Continue and
  song position. Start plays from the first bar on the clock's first pulse.
- What is queued already follows too, so a new tempo is heard at once. While a clock
  comes in, setcps and the pages' tempos wait; if it goes away the music plays on.
- **Clock sync correction** plays earlier or later than the clock.
- docs/tidal_midi_clock.md.

### Config menu: perform mode, MIDI devices and new projects

- **Config > Perform** (Original Tracker): when Launch's Note / Instrument /
  FX1 / FX2 start a block (1 to 16 bars), what Time's do (loop, jump, a roll of
  1/4 to 1/64), how long a press on a Moves pad counts as held (0.2 to 0.8 s),
  and whether a whole page in Launch stops the other tracks.
- **Config > General > New project tempo** (60 to 200 BPM): a new project starts
  with that setcps line. At 138, Tidal's own tempo, there is no line, as before.
- **Config > MIDI devices**: the MIDI channels, CH1 to CH16; pick which of the
  loaded MIDI device files is on each. The files stay as they are; the channels
  are kept in `/Tidal/Channels.txt`, for every project.
- Gone are 17 stock settings that did nothing here: Metronome, Recording options and
  threshold, Performance presets, Pattern divider / arrangement / top info,
  Pads preview, Note display, Numbering mode, Radio region, Notes in and its
  channel. Copy the new `System/Text/config_hints.txt` to the card for the
  descriptions.

### `jux` in stereo (Original Tracker)

- Notes that sound together on a track each keep their own pan. The two copies of
  a `jux` came out on one side, both on the last one's. It needs `# voices 2`,
  or only one copy plays. The Mini has one voice per track, so not there.
- A note panned to one side no longer clicks on the other.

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

### Free typing in the desktop app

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

### Tracker projects in the desktop app

- The desktop app opens a Tracker project's folder, on the card or a copy
  (`apps/desktop/run.sh FOLDER`): its pages, lets, MIDI devices, templates and
  instruments. Saving writes only the files you changed, and asks first if
  one of them also changed in the folder meanwhile.
- `.pti` instruments play through SuperDirt with their own start / end, loops,
  slices, tuning, volume, pan, volume envelope and filter. Run the
  `tracker.scd` the app makes once in SuperCollider (apps/desktop/PLAN.md).
  Granular and wavetable instruments are silent on the PC for now.

### Bring your Tidal songs (on the computer)

- `apps/convert`: `tidal2tracker` turns `.tidal` files written for SuperDirt and
  the sample folders they use into projects: pages, instruments and all. A
  project per song, or several songs as pages of one (`--into`).
- Synths become MIDI blocks for the Tracker Synths engines on a Mini or
  Tracker+. SuperDirt's `tb303`, `superpiano` and `superfm` become the CP303,
  CPiano and CX7 engines, with their controls and MIDI files; other synths get the
  nearest engine. Those three need a Tracker Synths version after 1.0.0. Every note
  is compared with the original, and what can't be converted is listed. apps/convert/README.md has the details.
- In the desktop app: Ctrl+N opens a Tidal song as a new project, Ctrl+I imports
  one as new pages of the open project. The project's own pages, instruments and
  MIDI files stay as they are, and a sound it has already is used again.

### Flash room on the Original Tracker

- The five built-in fonts are packed tighter (deflate, `util/pack_fonts.py`,
  unpacked by `core/libs/NewDisplay/Inflate.cpp`): 14 KB instead of 36 KB, the
  same pixels.
- The flash reserved for TrackerHead (`TC_FLASH_RESERVE`) goes from 16 KB to
  4 KB: its typing receiver is in the firmware since 1.1, only the encoders are
  still to come.

- The Sample Loader, the popups and the file manager's steps are built for size:
  6 KB less.

### Buttons that stopped working come back

- One failed message to the chip that reads the buttons could leave every
  button dead while the wheel, sound and screen went on, sometimes until the
  USB cable was pulled (the power button doesn't cut the chip's power). The
  Tracker now notices and sets the chip up again within about a second, also
  at start-up. The pads have the same chip and the same fix.
- The Tracker Mini and Tracker+ have it too.

### Long samples start on time while you scroll

- A long one-shot plays from the SD card, and a slice of one is silent until its
  first read. That read waited for the screen, so scrolling or turning the
  wheel quickly cut the start off slices. The reads now go on in between.

### Fixed: a project that can't be opened no longer mixes two projects

- The Tracker checks a project's `project.mt` before it lets go of the one that is
  open. If it is missing or damaged, a message says so and nothing changes. Before,
  the old code stayed on screen under the new project's name, with no message, and
  a save wrote it over the new project and deleted its instruments.
- If the card fails later on, you get a message and a new, empty project.

### Fixed: the sample menu left out instruments past the 40th

- Instrument on a sample name lists each instrument once, so all 48 are in
  the menu. It had four lines for each (`kick`, `kick:1`, `kick:2`, `kick:3`)
  and room for 160.
- Slices are reached another way: `# n 2`, or Shift + jog on the name
  (`kick:2`). On the Mini: hold Shift+Instrument and press + / - (10 slices
  at a time with +10 / -10). Shift with + / - is still the master volume.

### Fixed: `slid` with a short `legato`

A MIDI step with `slid 1` now lasts until the next note, also in a line with `# legato 0.6`, so it slides. Steps without a slide keep their short length.

### Fixed: functions missing from the menus on MIDI blocks

`off`, `echoWith`, `fix`, `unfix` and `contrast` are now in the function menus of MIDI blocks (m1-m8). They always worked there, but their ready-made arguments used `crush` or `speed`, which only sample tracks play, so the menus left them out. MIDI blocks now get arguments that work there, such as `off 0.25 (|+ n 12)`. Sample blocks are unchanged.

---

## [1.1.0]

### Type on a Bluetooth keyboard (TrackerHead)

With a TrackerHead box on the MIDI in jack, a PC keyboard drives the Tidal editor: arrows, `[` `<` `{` `(` `*` `/` and the other symbols, Ctrl+Enter to evaluate, `1`-`8` for the slots, Ctrl+C / V / Z / S, and plain typing for comments and names. The keys are in [`docs/tidal_typing.md`](docs/tidal_typing.md). It uses CC 20-22 on MIDI channel 16, which no longer reach "CC in" from the jack.

### Block templates

Ready-made blocks from a text file: `/Tidal/Templates.txt` on the SD card for every project, and a project folder's own `Templates.txt` (a template with the same name and kind replaces the shared one). Each template is a `--` name line followed by its block; `{3}` is instrument slot 3 (on an m block: MIDI identity 3) and becomes its name when the template is used. Lines starting with `--` above the name are comments. An example is in [`tidal/proto/Templates.txt`](tidal/proto/Templates.txt).

```haskell
-- four on the floor
d1 $ s "{1}*4" # gain 0.9

-- drum stack
m1 $ stack [drum "bd ~ bd ~",
  drum "~ sn ~ sn"] # s "{1}"
```

* **Shift+Instrument on an empty slot** (or the new-block placeholder) lists the templates of the slot's kind: `d` templates on d1-d8, `m` templates on m1-m8. The block goes into the slot you are on. A template that names an empty instrument slot is left out.
* Lists in a template (or any loaded file) can put the comma at the start of the next line, Haskell style; each element keeps its own line.

### Pages

A project can have up to 32 pages of code. Every page uses the same tracks (d1-d8, m1-m8), the same instruments and the same lets.

* **Hold Pattern**: the soft keys show the pages. Press one to switch to it; `[name]` is the page you are on and `*` marks a page with something playing. The key after the last page, `+ page`, adds a page. With more than 7 pages, Screen 1 and Screen 8 scroll (`<` / `>`).
* A thin row of tabs at the top of the code shows the pages when there is more than one. A page with a playing block has a green background.
* Switching pages doesn't stop anything. Evaluating d1 on page 2 replaces whatever d1 was playing from page 1. On a page whose d1 isn't the playing one, its `d1` is orange (edited), not green.
* **Pattern + Shift+Config** renames the page. **Pattern + Shift+Delete** deletes the page, only when it has no blocks left; the pages after it move up.
* Files: every page is `Pages/NN-<name>.tidal` in the project folder (`Pages/01-intro.tidal`, `Pages/02-drop.tidal` ...), page 1 included; the lets are in `lets.tidal`. A project from 1.0 (`<project>.tidal`) still opens, and the next save moves its code to `Pages/01-page1.tidal`. You can add or rename page files on a computer: they open in name order. Undo starts again on each page switch.
* **Pattern** pressed alone on the lets page goes back to the code. Renaming a let only takes letters and digits (a small letter first); the other keys are greyed out.
* **Unmute all** is now Pattern + pad 12 only (Pattern + Screen 8 is a page key). On the Mini, Fn1 + Middle still unmutes all.

### Lets

Name a pattern or an effects chain once and use it in any block, as in Tidal:

```haskell
let beat = "bd*2 [~ sn]"

let wet = room 0.3 # size 0.8

d1 $ s beat # wet
```

* **Shift+FX2** switches the code view to the lets page: only the lets, edited with the same keys as blocks. Note / Instrument / Screen 1-8 on the empty page start `let0`; Insert on a let's top adds a new one below it. Shift+FX2 again (or a slot pad) goes back to the code.
* **Play on a let** checks it and re-evaluates every playing block that uses it. An edit that would break a block using the let is refused, and a let can only be deleted when nothing uses it.
* **Bare mini-notation lets.** On an empty let, Screen 1 / Shift+Screen 6 (`""`), `[ ]`, `< >` and `{ }` start a bare pattern (`let let0 = "~"`, `"[~ ~]"` ...), Note starts `"0"` and Instrument `"<first instrument>"`; pads fill in numbers or instrument names. A bare let of numbers or names works wherever its words fit, so `let riff = "0 3 7"` can be used by `n riff` on one block and `s riff` / `note riff` on another.
* **Shift+FX1** on a block lists the lets that fit at the cursor: the name in place of a pattern, or `# name` after it. On a function (`s "bd"`) the name replaces its `"..."`.
* **Shift+Config** on the lets page renames the let on the keyboard screen; every use of it is renamed too (Ctrl+Z undoes it).
* Lets belong to the project, so every page can use them. They are saved in `lets.tidal` in the project folder. A let can use other lets (up to 8 deep).

### Unmute all on Pattern + pad 12

Hold Pattern and press the top right pad to unmute every slot. The pad lights while any slot is muted. (Pattern + Screen 8 is now a page key, see Pages.)

### CE's file browser, file manager and viewers

Merged from Polyend Tracker CE (its `main` after 1.1.1):

* **File browser** (File > Open / Save As, the Sample Editor's Load / Export): the folders on the left, the recent projects next to them; it remembers the last folder of each place it is used.
* **File manager** (File > File): two panes, copy / move / rename / delete / new folder. Renaming or copying a project folder keeps its code, also for a project from 1.0 whose code file still has the old name.
* **Image and text viewer** (PNG / JPG / BMP, `.txt` / `.nfo` / `.ans`); a project's `project.nfo` opens once, the first time the project is loaded.
* **Sample Loader**: up to 8,192 files in a folder, and a list that scrolls faster.
* **Sample Editor**: effects (`.ptfx`) from any folder, with presets, and WAV export of the edited sample.
* **Display**: the frame is built by the Tracker instead of the display chip and only what changed is sent, so highlights and menus redraw sooner.
* **Sample playback** reads samples faster, so a voice costs less CPU, and previewing a sample no longer leaves static.
* USB fixes (audio out and storage mode).

**The SD card needs a new `System` folder**: copy it from the release (or the build's `tracker-cycles-sd-card` download) to the root of the card. It holds the second font, the themes, the hints and the Sample Editor effects. Move your own `/Effects` and theme files to `/System/Effects` and `/System/Themes`. Without it everything still works with the built-in font and theme, and the Tracker shows a message at startup.

Not taken from CE: stereo samples, its new audio engine, and everything for patterns, songs, performance mode and recording.

### Flash reserved for TrackerHead

The Original Tracker build keeps 16 KB of flash free for the TrackerHead receiver and fails to link if the firmware grows into it (`TC_FLASH_RESERVE` in `platforms/mk66/makefile`; test images have no reserve).

### MIDI identities

Describe your MIDI gear in text files, one per device: its channel(s), mono / poly / drum machine, named CC parameters, drum sound names and presets. Put your rig in `/Tidal/Midi/` on the SD card and every project uses it; a file in a project folder's own `Midi` folder with the same `name` replaces that device for that project only (other names are added). The format is in [`docs/tidal_midi_identities.md`](docs/tidal_midi_identities.md). The files load with the project and the status screen (Shift+Master) lists them (`*` = the project's own), or the first error with its line number.

* `# s "td3"` on a MIDI block (m1-m8) sends its notes on the TD-3's channel. `# midichan` still wins; without `s` (or with `s "midi"`) a block plays on its own channel as before. An unknown name skips the note and the status screen says so.
* Instrument on a MIDI block jumps to its `s` pattern (an empty slot starts `n "0" # s "<first device>"`), and the pads there pick devices.
* Named parameters: `m2 $ n "0" # s "nymphes" # cutoff 30 # lfo1rate 90` sends the Nymphes' CCs with each note (on the device's channel; the Mono Station's `chan b` parameters on its second). FX2 on a device's block lists its parameters; the default value is the middle of the range.
* Drum machines: `m3 $ drum "bd [~ sn] bd sn, ch*8" # s "drumbrute"` plays the drum names from its file (`drum bd 36`). Instrument on a drum machine's block jumps to the `drum` pattern and the pads pick its sounds; press Instrument again for the `s` pattern (the device).
* Drum stacks: `stack [drum "bd*4", drum "~ sn", drum "ch*8"] # s "drumbrute"`, one voice per line. In a `drum` pattern, Instrument's menu has "+ drum voice (stack)" to add a voice; Shift+Instrument steps through the voices and the device.
* Two-channel devices (the Mono Station): `m4 $ n1 "0 3 5" # n2 "0 7" # s "mono" # cutoff 40` plays n1 on the first channel and n2 on the second, each with its own rhythm; CCs go once, on their own channels. On its block Note goes to n1, again to n2. Both halves light their own steps as they play (fixed after MIDI RC7: the highlights were mapped as if the block weren't split).

### MIDI tracks are m1-m8

The eight MIDI tracks are now written `m1` ... `m8` (they were `d9` ... `d16`). Files that say `d9` ... `d16` still load, and are saved as `m1` ... `m8` the next time you save. The status screen, pad labels and messages use the new names. `jumpMod` / `jumpIn` keep Tidal's slot numbers (`jumpIn 9 4` is m1).

### Acid lines on MIDI tracks (m1-m8)

For 303-style synths such as the Behringer TD-3: slide, accent, octave and note / tie / rest timing, each as its own mini-notation pattern next to the notes. Each pattern can have its own length, so `{...}%16` on every one gives polymeters. The details are in [`docs/tidal_acid.md`](docs/tidal_acid.md).

```haskell
m1 $ time  "{1 1 0 ~ 1 1 ~}%16"       -- 1 = note, 0 = tie, ~ = rest
   # note  "{c2 c3 ef2 g2 bf2}%16"
   # oct   "{1 1 2 1 0 1}%16"         -- 0 / 1 / 2 = an octave down / as written / up
   # acc   "{0 0 1 0 0 1 0 1 0}%16"   -- accent (velocity 127); t / f work too
   # slid  "{0 0 0 1 0 0 0 0 1 0}%16" -- slide into the next note
```

* Put `time` first, so it gives the rhythm and the other patterns are read on its steps.
* A slide holds the note until the next one has started. A slide or tie to the same pitch holds one note instead of starting a new one.
* Accent sends velocity 127. Other notes on such a line are sent at 80 unless you give a velocity, which keeps them below the TD-3's accent threshold.
* The four controls are in the `#` controls menu on MIDI blocks; the jog wheel toggles 1 / 0.

### USB storage and USB audio out (from Tracker CE)

* **USB storage** (Config > USB > Storage): mount the SD card on your computer over USB to copy samples, projects and `.tidal` files. While it is mounted the Tracker hushes, writes your code to the card first, and holds autosave and sample-folder loading until you end the mode. The code stays in the editor. The mode can't start while a sample folder is loading.
* **USB audio out** (Config > USB > Audio: `Off` / `Output (2 out)`): the master mix as a 44.1 kHz / 16-bit stereo USB audio device, to record a set into a DAW. Connect the Tracker directly to the computer (no hub). USB audio input isn't offered (the sample recorder it fed was removed). On a busy set, streaming adds audio-interrupt load.
* Ported from Tracker CE (USB storage and audio for the Original Tracker, and its Windows mount fix); stereo samples from the same CE change are not included.

### Editor polish (Original Tracker and Mini)

* **Scrolling up** through blocks that are more than a page: the cursor moves up through the blocks on screen, and the page scrolls only when the current block reaches the top (it used to scroll on every step).
* **Screen 2 `#` / FX2 at the end of a block** append the new control (on the last value, e.g. the `0.3` of `# room 0.3`, they used to say "nothing fits here"). From inside any control the new one goes straight after it, without brackets (`# gain 0.9 # crush 4 # room 0.3`, not `# (gain 0.9 # crush 4)`).
* **Copy on a `#`** (the `#` itself, or the stop just before it) copies the whole control, `# gain 0.9`. **Paste** of it on a `#` replaces that control; anywhere else it is added at the end of the block. Other operators (`|+ n 12` ...) work the same way.
* **New blocks** (Insert at a block's top, then a slot pad) start as the empty placeholder above the current block, like the one Delete leaves, instead of `dN $ silence`. Note / Instrument / Screen 1-8 start it, Up / Down leave it.
* **Pads in Bool patterns** (the acid `acc` / `slid` / `time`, `struct`, `mask` ...): pad 1 enters `0`, pad 2 `1` (`f` / `t` in a pattern written with t / f), pad 48 a rest `~`. On the Mini's note entry these are Screen 1, 2 and 8.
* **Highlights on every pattern:** each note now lights the steps of up to 6 patterns of its block (was 2 on the Tracker), so an acid line's `time`, `note`, `oct`, `acc` and `slid` all light as they play, like `n` / `s`. Costs 1 KB internal RAM and ~31 KB SDRAM.
* Copy no longer moves the cursor back to the start of the block when it is on an operator, and a slot pad pressed while on a `#` no longer leaves the cursor on the new block's operator.
* **Function arguments light too:** a patterned argument lights with the notes its value makes, e.g. the `1` / `2` of `fast "<1 2>"`, the `2` / `3` of `ply "2 3"`, `degradeBy "0.1 0.2"`, `euclid "<3 5>" 8`. A step's own `*2` or `(3,8)` inside `"..."` doesn't light, and neither does a plain number argument (`fast 2`). Costs 512 B of internal RAM.
* **The block's `$` is a cursor stop** (cursor mode): Left from the pattern's first token selects the `$` after `dN`, and Insert or Screen 1 there put a `$` function in front of the whole pattern (`d1 $ fast 2 $ every 4 ...`). It used to be a thin bar just before the first function, which was easy to miss, so Left seemed to jump straight to `dN`.
* **Up / Down on wrapped lines** (cursor mode): a block too long for one line wraps on screen, and Up / Down now move through those screen lines. They used to jump over the wrapped part to the next block.
* **Wrapped long lines no longer overlap** other text on the Tracker's screen. Characters in the last columns (from x 768) were drawn about 512 pixels to the left.
* **Shift+Delete removes a selection** as Delete does. Shift is usually still held after selecting with Shift+arrows, and Shift+Delete used to remove a step next to the cursor and keep the selection. Selecting from the `2` of `bd*2` now selects the step `bd*2` (it selected the `2` on its own, and Delete turned it into `bd*~`).
* **Play on the other screens** (sample loader, config, project, instrument, master, sample playback) no longer stops all patterns; it does nothing there. Play / Shift+Play in the Tidal editor evaluate and silence.

### Other changes

* Moving the cursor quickly over MIDI blocks (drum patterns most) no longer stalls the screen or drops audio: the pad lights searched the block for its device about 2,300 times per key press; they now reuse the answer until the code or cursor changes.
* MIDI: a note of a pitch that is still sounding (overlapping notes, e.g. `legato 2`) now releases the old note before it starts again.
* Flats are written with `f` (`ef2`), as in Tidal; `eb2` now says so in its error.

---

## [1.0.1]

### Changed

* The example project is withdrawn for now. Its samples came from the Tracker's stock library, which may not be ours to share; a new example project is coming in [`docs/ExampleProject/`](docs/ExampleProject/).
* **Licence:** the parts written for Tracker Cycles (the pattern engine, the editor and their firmware glue) are now GPL-3.0-or-later, with an additional permission to combine them with Polyend Tracker CE, at the request of TidalCycles' author. Everything inherited from CE keeps CE's licence. See the README's licence section.
* The firmware is otherwise the same as 1.0.0.

---

## [1.0.0] - First release

### Added

* **Tidal pattern engine.** Patterns are written in real Tidal syntax and evaluated on the Tracker. The engine is type-checked like GHC would, and checked against event lists captured from Tidal 1.10.3 (241 exact cases; random functions are checked by their behaviour).
  * About 140 functions and operators: time, structure, randomness, layering, harmony, signals, pairs (`within`, `zoom` …), conditional ones (`fix`, `contrast`), restarts (`qtrigger`) and the operator families (`#`, `|+|` … `|%|`, `|**|`, `|<|`, `|>|`). The list is in `docs/tidal_code_tree.md`.
  * `d1`–`d8` play the 8 sample tracks. `d9`–`d16` send MIDI notes, CCs, pitch bend, program changes and aftertouch (`midichan`, `ccn`, `ccv`, `midibend`, `progNum`, `miditouch`); a pattern with no `n` / `note` sends just those messages.
  * `setcps` sets the tempo; MIDI clock out follows it.
  * `slice` plays one part of a sample per event (begin / end), exactly on the Tracker; `splice` also fits the part to the event's length.
  * `mute` / `unmute` / solo / `hush`; launch modes `jumpMod` / `jumpIn`.
* **Scheduler.** Patterns are queried on the main loop ahead of time, so the audio interrupt only plays the notes that are due.
* **Sound mapping.** Tidal controls map onto the Tracker's engine: gain, pan, filters, resonance, delay / reverb sends, bit crush, overdrive, sample start / end, envelopes, pitch and slices.
  * `# voices 1-3` (Tracker Cycles' own control) gives a track overlapping notes. The editor adds or raises it when an edit brings in layering (`jux`, `off`, `superimpose`, echoes, `ghost`, stacks, chords); a value you lower yourself stays.
  * A load-driven governor keeps at most 16 notes sounding.
* **Code editor on the Tracker.** A structured editor works on the code tree, so the code is always valid.
  * Two editing modes, switched with Rec. Cursor mode (the default) moves token by token and line by line, like a text editor that only allows valid code. Tree mode moves through the code tree.
  * The jog wheel changes values in steps that suit what they mean. The pads enter notes, instruments and chords.
  * Screen 1 / 2 open the functions and controls menus, which only offer choices that type-check (alphabetical). Screen 3–6 put `[ ]`, `< >`, `{ }%4` or a euclid `( )` around the step at once; Screen 7 is random choice `|`; Screen 8 changes an operator (`#` → `|+` …) or adds one.
  * Shift + Screen 1–8: step marks `*`, `/`, `!`, `@`, a layer `,` (chords, polyrhythms), `""` (a number as a pattern), `?` / `..` / a line break by context, and undo.
  * Delete unwraps functions and operators and never leaves a hole. Insert adds a `$` function or a `#` control depending on where the cursor is. Copy, paste and block duplication.
  * Play evaluates the block; hold Pattern and press pads to mute, Shift + Pattern to solo.
  * Functions that layer notes (`jux`, `off`, echoes, stacks, chords) add `# voices` for you.
  * Evaluating flashes the block green (accepted) or red (refused).
  * Several blocks per `dN`, line breaks, and block comments (edited on the Tracker's naming keyboard).
  * Each event's steps light up as they sound.
  * The status view (Shift + Master) shows tempo, audio load, voices and errors.
* **Projects.** The code is saved with the project as `<Name>.tidal`, and the working copy is saved about 2 s after each edit. Instruments, samples and settings load and save as before.
* **Tidal sample folders.** Shift + Sample Loader loads a `/Tidal/<folder>/` of WAV files as one sliced instrument, so `s "bd:3"` works as in SuperDirt.
  * It converts most WAV formats and reports refused files in `/tidal_folders.txt`.
  * Loading waits whenever the scheduler needs the main loop, so it doesn't cost notes.

### Changed

* **Audio CPU load.** Idle voices, delay and reverb no longer process silence; the reverb runs at half rate. Together these cut the base audio load from about 60 % to about 7 %.
* **Reduced firmware.** The pattern editor, song mode, step sequencer, performance mode, sample recorder, audio export and MOD / IT import / export are removed. The Tracker is a Tidal instrument now.
* **Version label.** The firmware is named `PolyendTracker_Cycles_<version>.ptf` and shows `tracker-cycles <version>`.

### Known limitations

* Original Tracker (MK66) only.
* No SuperCollider synths. Playback rate is approximated through tuning. `chop` / `striate` are not available on the device yet.
* No lambdas, `let` or user-defined functions. Tuples are pairs only. `echoWith` / `plyWith` are limited to 8 layers.
* Random functions follow Tidal's probabilities, not Tidal's values.
* At most 48 instruments and 48 files per sample folder, and about 7.5 MB of sample memory.
* Loading a sample folder can pause the screen briefly; load folders before a performance.
* While several patterns play, a menu with many choices opens at once but can take a moment to finish checking which choices fit ("checking k of N"); the same menu in the same kind of place is remembered and opens checked.
* A sample whose name has no letters (`808 5.wav` → `808_5`) can't be used in a pattern; rename the file to include a letter.
