# Upcoming Changes (Unreleased)

Changes merged since the latest release. They are not in the release download yet; the build workflow publishes test builds for every push (see the Actions tab).

For what is in the current release, see [`CHANGELOG.md`](CHANGELOG.md).

---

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
