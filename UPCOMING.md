# Upcoming Changes (Unreleased)

Changes merged since the latest release. They are not in the release download yet; the build workflow publishes test builds for every push (see the Actions tab).

For what is in the current release, see [`CHANGELOG.md`](CHANGELOG.md).

---

### MIDI notes on time with device parameters

- A block that sets parameters of a MIDI device (`# cutoff`, `# room` ...) sent
  every one of them in front of every note. On the MIDI Out jack that takes ~1 ms
  each, so Am-En's `m4` played 8 ms late, and the other MIDI tracks behind it up
  to 24 ms. Now only the values that change are sent, a few ms before the note.
- One unchanged value goes along with each note, in turn: a knob turned on the
  device still comes back to the code's value, a few notes later rather than at
  the next one.

### Silence tracks from the pads

- With Pattern held, each row of pads has one job: pads 1-8 mute d1-d8, 13-20
  silence d1-d8, 25-32 mute m1-m8, 37-44 silence m1-m8. **m1-m8 mutes moved**
  from pads 13-20 to 25-32.
- Silence is what Shift + Play does: the track stops, its code stays, and Play
  starts it again. It also stops a track that plays from another page (Shift +
  Play now does too).
- The silence pads are bright for the tracks that play, and off otherwise.
- Shift + Pattern still solos on the mute rows; pad 12 still unmutes all.

### Scrolling goes line by line, and doesn't cost notes

- The code scrolls one row at a time, just far enough to show the cursor, also
  in a wrapped line. It jumped to fit the whole block. Going straight to another
  block still shows all of it, if it fits.
- In a full song, drawing the screen could keep the next notes from being worked
  out in time, and the music stalled (Am-En, while scrolling its long m4). When
  the notes run short, they go first now and the screen is drawn less often.

### Flash room on the Original Tracker

- 12 KB more room, with nothing changed on the Tracker: code for C++
  exceptions, which the firmware can't use, is no longer in it.
- The build ends with the exact figure, `Original FLASH: ... B free`.

### const

- `const` works: `every 4 (const $ s "cp*2") $ s "bd*4"` plays another pattern
  every fourth cycle, as in Tidal. It goes wherever a change goes (`every'`,
  `sometimes`, `while` ...). On the Tracker: FX1 on the change (`rev`,
  `(fast 2)`), then `const`.

### Grey means muted

- A muted track's blocks are grey, and their steps still light as they pass, in
  grey. Everything else keeps its colours: a dN's other blocks, and the change
  inside an `every` while it isn't applied.
- A sound that is still being loaded is yellow in the code (the whole block was
  grey). Missing ones stay red.
- The desktop app and its projector view do the same.

### Sample loading comes to rest

- When what plays and the page's bank were more than 48 sounds together, the
  spare sounds of the bank were loaded and unloaded in turns without end, and
  the card was read all the time. Launch did the same with the other pages'
  sounds. A sound loaded ahead no longer takes the slot of another one.

### Background loading gets in the way less

- The loader pauses between its steps, so the screen and the keys get their
  share, and the page is only drawn again when one of its own sounds changes.
- In Launch, what plays goes before the sounds of the four pages shown: a large
  page could be played with silent tracks, because the others held the memory.
- A Launch pad waits until its sounds are loaded and switches at the next bar
  after that. Until then what plays goes on (it switched with notes missing).
- "Live program full" after playing many pages: the names of sounds that no
  longer play are cleared.

### Desktop app for Windows

- The desktop app runs on Windows by itself: unzip and start it, no WSL and
  nothing to install. It finds a Tracker on USB, converts songs and sends to
  Spout as before. Sound still needs SuperCollider and SuperDirt; the folder has a
  guide and two scripts for them (apps/desktop/windows/README.txt).

### Desktop app: a new empty project

- Ctrl+Shift+N (or "Empty project" on Ctrl+N's page) asks for a name, opens an
  empty project and goes on to the songs to import. The first one becomes page 1.
- The song pages take several songs at once: Space marks them, in the order of
  their pages.
- `tidal2tracker --new NAME` makes the empty project.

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
