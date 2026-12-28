# Upcoming Changes (Unreleased)

Changes merged since the latest release. They are not in the release download yet; the build workflow publishes test builds for every push (see the Actions tab).

For what is in the current release, see [`CHANGELOG.md`](CHANGELOG.md).

---

### Free typing (1.2, desktop app first)

- In the desktop app the letters, digits and symbols type code. What you type
  is a draft at the cursor; the code only changes when it fits, so it is valid
  at every moment. **Tab** takes the suggestion (Up / Down pick another),
  **Space** or **Enter** takes the text as typed, **Esc** drops it. One that
  doesn't fit turns red and says why.
- A function or control arrives with its usual value selected: `fas` Tab `4`
  gives `fast 4 $`. Typing the whole line (`s "bd*2 sd" # gain 0.8`) works too.
- `[`, `<` or `{` in a pattern makes a group at once and the cursor holds the
  other bracket: Left / Right take steps in and out.
- `|` and `,` after a step start a new layer: `s "bd | sd"` becomes
  `s "[bd | sd]"` (one of them each cycle), `n "0, 7"` a chord. After the
  closing quote `|+|`, `|+` and `+` are operators.
- A US keyboard under the UK layout has no `|` key: Shift+\` types it there,
  and Shift+3 (£) types `#`. Ctrl+\ types `|` on any layout, and `\` types
  `~`, for small keyboards without a `` ` ~ `` key.
- **Ctrl+Enter** plays (it takes an open draft first; if that doesn't fit,
  nothing is evaluated). **Ctrl+Space** switches the keys between typing and
  the pads by position; as pads, Space plays as before.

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
