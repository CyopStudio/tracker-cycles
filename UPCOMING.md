# Upcoming Changes (Unreleased)

Changes merged since the latest release. They are not in the release download yet; the build workflow publishes test builds for every push (see the Actions tab).

For what is in the current release, see [`CHANGELOG.md`](CHANGELOG.md).

---

### Grey means muted

- A muted track's blocks are grey, and their steps still light as they pass, in
  grey. Everything else keeps its colours: a dN's other blocks, and the change
  inside an `every` while it isn't applied.
- A sound that is still being loaded is yellow in the code (the whole block was
  grey). Missing ones stay red.
- The desktop app and its projector view do the same.

### Desktop app for Windows

- The desktop app runs on Windows by itself: unzip and start it, no WSL and
  nothing to install. It finds a Tracker on USB, converts songs and sends to
  Spout as before. Sound still needs SuperCollider and SuperDirt; the folder has a
  guide and two scripts for them (apps/desktop/windows/README.txt).

### Encoders in code

- Push one of eight encoders with the cursor on a number and it takes the
  number's place: `ply E1(4)`. The value follows the knob, in its own colour, and
  is heard without Play. Assigned somewhere else before, it leaves its last value
  there as a number. Push anywhere else: the start value and back; turned while
  pushed: fine steps.
- MIDI blocks send the control changes of a turned encoder at once.
- Encoder and keyboard messages (channel 16) also work over USB MIDI.
- They need a box that sends the messages (TrackerHead; the CC numbers are a
  draft). To try it in the desktop app: Ctrl + F1-F8 and Ctrl + the mouse wheel.
  Details: docs/tidal_encoders.md.

### Converted Tidal songs: no silence in the samples

- The song converter (and Open / Import Tidal song in the desktop app) takes the
  silence off the start and end of every sample, also inside sliced instruments.
  Pauses inside a sample stay, and a sample that the code cuts up or loops keeps
  its full length, so it stays in time.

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
