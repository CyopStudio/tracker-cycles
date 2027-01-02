# Instrument banks and background loading (1.2)

A project has eight banks of instruments, A to H, 48 slots each: 384 sounds.
Only what is needed is in the sample memory: what plays, what the page shown
names, then as much of the page's bank as fits. The rest stays on the card
and is loaded in the background while the music goes on.

**Not measured on a Tracker yet**: loading times on a real card, moving
samples in memory while they play, and the time it takes to read 32 pages.

## What you see

**Code editor**

- Each page has a bank: the pads in an `s` pattern, the sample menu and
  the templates' `{3}` use it. The wheel on a sound goes on from bank to bank. A new page starts with the bank of the page
  you came from.
- **Hold Instrument**: Screen 1-8 are the banks (with the slots used), the
  pads' names show on the screen. Pick a bank and let go: the page uses it. A
  pad pressed while holding puts that sound into the code, and the page keeps
  its bank. A short press does what Instrument always did, now on release;
  held longer than 0.4 s without a choice it does nothing.
- On a sound in an `s` pattern, the line under the code says where it is:
  `break1: bank B, slot 3`.
- A **yellow** name is still being loaded. Its block can be edited
  but not played yet ("break1 is still being loaded"); what plays carries on.
- A **red** name is missing, or doesn't fit in memory beside what plays. The
  block can be played, with that sound silent. On a missing one Instrument
  offers "Find kick...": the Sample Loader opens in `/Instruments` on the card,
  a folder for sounds you share between projects, on a file of that name if
  there is one and with an empty slot of the page's bank selected.
- Typing suggests the page's bank first, then the others.
- Bluetooth keyboard (Num off) and desktop app: Ctrl + numpad `/` and `*`
  step through the banks.

**Sample Loader, Params, Sample Playback, Sample Editor**

- Hold Instrument: Screen 1-8 pick the bank, a pad goes to its slot. Opened
  from the code they start on the sound under the cursor.
- Dim names are only on the card. Previewing plays them from there.
- Memory bar: white plays or is on the page, grey can be unloaded, red are the
  marked files. Adding is refused only when the bank is full or the sound
  doesn't fit beside what can't be unloaded.
- Names are unique in the project: a second `kick` becomes `kick2`, and the
  Loader says so. Renaming changes the name in the code of every page and in
  what plays. A file added onto a used slot keeps the old name if some page's
  code uses it.
- Deleting a sound that code uses says on which pages. "Delete unused" removes
  the sounds of this bank that no page or let names.
- The Sample Editor needs the top of the sample memory for its buffers: page
  loading pauses, and on leaving what plays and what the page needs is loaded
  again.

## Files

| What | Project folder | Workspace |
| :--- | :--- | :--- |
| bank A | `instruments/N <name>.pti` (N = 1-48, as before 1.2) | `Workspace/instruments/` |
| banks B-H | `instruments/B/N <name>.pti` ... | the same, numbered on |
| the pages' banks | `banks.txt`, a letter per page (`AAB`); missing: all A | `Workspace/banks.txt` |

Old projects open with everything in bank A. Save writes only what changed;
Save As copies every sound, loaded or not. 1.1 opens a 1.2 project with bank
A only.

## How it works

- `tidal/core/sound_banks.*`: ids (bank * 48 + slot), folders, free names,
  which engine slot is reused. `tidal/core/sample_pool.*`: the sounds a block
  names (`forEachSound`) and where samples go in memory (`poolStep`). Both
  portable and tested (`test_sound_banks`, `test_sample_pool`).
- `core/tidal/tidal_banks.*` (device): the table of 384 instruments' settings
  in SDRAM; the engine's 48 slots are a cache of it (`take`, `slotOf`,
  `held`). `update()` runs once per main-loop pass and works only while 0.15 s
  of music is queued: 16 KB from the card, or 2 ms of moving, per pass.
- Order: what plays, what a sample screen has open, the page, then the page's
  bank into free room only. The least recently used that isn't needed goes
  first, and only when room is needed. A sound loaded ahead (the bank's others,
  Launch's other pages) never takes the slot of another loaded ahead, or the
  loader would go round for ever. A sample is moved by copying while its
  notes play on, or in place between its notes. The pages next to the one
  shown are not loaded ahead (their code isn't in memory).
- What plays may push out what the page (Launch: four pages) only shows, never
  the other way round: what then doesn't fit is red.
- After a step the loader rests as long as the step took (three times that for a
  sound loaded ahead, not at all for one that should be sounding).
  `shownVersion()` counts only what the page shows: the editor redraws on it.
- `tidal/editor/editor_banks.cpp`: the page's bank, Instrument held,
  `pageSounds()` (every page's names, read with a spare Program) and
  `renameSound()`. `EditorOutput::sound(name)` gives the view its yellow and red.
  Tests: `test_banks.cpp`.
- `banks::named()` keeps the hashes of all pages' names until the code changes.
- Desktop app: bank folders and `banks.txt` in `apps/desktop/project.cpp`;
  all sounds are loaded there.
