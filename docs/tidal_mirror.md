# The USB mirror (1.2, Original Tracker and desktop app)

What you play and type, for an audience and for visuals. The Tracker sends what
it knows, not a picture, through its USB cable; the desktop app turns that into

- the **projector** view: the code, its cursor and the lit steps, nothing else,
- **Spout**: the same view as live video with a see-through background, for
  TouchDesigner, Resolume or OBS on Windows,
- **OSC**: every note as it sounds, the clock, the code, the buttons.

All three can run together. They do the same for what the desktop app itself
plays, so visuals can be made without the Tracker and used with it.

The Tracker's other screens (Sample Editor ...) aren't mirrored: the projector
goes on showing the code. It stops in USB storage mode. The Tracker Mini doesn't
have it.

Not tried on a real Tracker or a Windows PC yet: see "Tested".

## Starting it

```
apps/desktop/build/tidal-desktop --tracker                     the Tracker's code, full screen on a second display
apps/desktop/build/tidal-desktop --tracker --osc 7000 --spout  and OSC to port 7000, and Spout
apps/desktop/run.sh my.tidal --projector --osc 7000            the same from the desktop app
```

| Option | |
| :--- | :--- |
| `--tracker` | show the Tracker on the USB cable instead of opening the editor |
| `--tracker-port PORT` | its port, if it isn't found (`COM5` in WSL, `/dev/ttyACM0`) |
| `--projector` | open the projector view at the start; `--no-projector`: OSC or Spout alone |
| `--osc [HOST:]PORT` | send OSC. Without a host: this PC, in WSL the Windows side |
| `--osc-delay MS` | notes and clock later, or up to about 150 ms earlier (`-50`), to line up with a slow projector |
| `--spout` | the view as a Spout sender |
| `--spout-size 1280x720`, `--spout-name NAME` | default 1920x1080, "Tracker Cycles" |

In the editor **Ctrl+Shift+E** opens and closes the projector. In its window a
double click or F11 is full screen and back; with `--tracker` Ctrl+Shift+E moves
it to the next display and Esc ends. The cable can be pulled and put back.

In WSL a hidden PowerShell reads the port on the Windows side, so nothing has
to be passed through (no usbipd). Only one program can have the port open.

Spout needs `apps/desktop/build/tc-spout.exe`, a small Windows program that the
app starts from WSL too: `sudo apt install g++-mingw-w64-x86-64`, then
`make -C apps/desktop`. Its colours have the alpha multiplied in, as
TouchDesigner expects.

## OSC

`d1` .. `d8` are the sample tracks, `m1` .. `m8` the MIDI ones. Notes and effects
go out when the note sounds. In TouchDesigner: OSC In DAT for everything, OSC In
CHOP for the numbers (`/tc/clock`, `/tc/fx/...`, `/tc/track/...`).

| Address | Values | When |
| :--- | :--- | :--- |
| `/tc/note/d1` | instrument, note (60 = the sample's own pitch), volume 0..1, seconds (0 = plays out) | a note. MIDI: `midi1` (its channel), the MIDI note, velocity 0..1, seconds |
| `/tc/fx/d1/NAME` | the value | just before a note, for each effect in it, by its name in the code. Hz: `cutoff` `hcutoff` `bandf`. Seconds: `attack` `release` `delaytime`. 4..16: `crush`. 0..1: `resonance` `pan` `room` `size` `delay` `delayfeedback` `shape` `begin` `end`. Also `slice`, `reverse`; MIDI: `cc74` ..., `midibend` -1..1, `miditouch`, `progNum` |
| `/tc/clock` | cycle, place in it 0..1, cycles per second | 50 a second |
| `/tc/track/d1` | playing, muted, soloed (0 / 1) | on a change |
| `/tc/code/d1` | the block's code on the page shown, "" = none | on a change |
| `/tc/eval` | `d1`, 1 accepted / 0 refused | Play |
| `/tc/move` | the move's code ("" = off), its tracks (`d1 d3`), the cycle it starts at (0 = at once) | perform mode |
| `/tc/drop` | the same code, tracks | when that cycle comes |
| `/tc/lit` | `d1`, line, column, text | a step lights up |
| `/tc/line` | line, its text | on a change: the screen as it is, with what is being typed |
| `/tc/cursor` | line, column, characters selected (0 = between two) | on a change |
| `/tc/page` | number, name | on a change |
| `/tc/menu` | title, the item chosen; "" "" = closed | on a change |
| `/tc/message` | text, 1 = an error | on a change |
| `/tc/perform` | 1 = perform mode is open | on a change |
| `/tc/button` | name (`play`, `s1` .. `s8` the Screen keys, `song` ...), 1 down / 0 up, Shift | in the code editor |
| `/tc/pad` | 1..48, 1 / 0, Shift | in the code editor |
| `/tc/wheel` | clicks, + or -, Shift | in the code editor |
| `/tc/load` | audio load %, notes sounding, most allowed | 25 a second (the desktop app: 0) |

Lines and columns count from 1, lines from the top of the screen.
`/tc/page`, `/tc/track` and `/tc/code` are also sent every 10 seconds, for
visuals that were started later: flash on `/tc/eval`, not on these.

With real Tidal (`--backend tidal`) there are no notes and no clock: Tidal
plays them itself. A cc of a MIDI device's own parameter comes as `ccNN`.

## How it protects the music

- The audio interrupt does nothing for it. The main loop reads the notes the
  scheduler has queued, up to 250 ms before they sound, and sends them with
  their exact time; the app waits for that time. A note taken back by an
  evaluate or a move is taken back in the stream too.
- What is on the screen is only looked at while the notes are at least 150 ms
  ahead, for a quarter of a millisecond per pass of the main loop (one piece may
  take a little longer).
- Nothing waits for the PC. Messages go into an 8 KB buffer, whole or not at all;
  1 KB of it is only for notes, the clock and buttons. At most four USB packets
  are on their way, so MIDI over USB has the rest.
- A line of the screen or a block that found no room is sent later, as it is
  then. Notes that find none are lost, for the visuals only.
- No program has the port open: nothing is done at all.
- On other screens and in perform mode the code isn't drawn by the Tracker, so
  it is laid out for the mirror 10 times a second.

3.3 KB of flash, 12 KB of SDRAM.

## The stream

`tidal/editor/usb_mirror.h` has the messages. The Tracker's Entry (48 bytes per
note) goes as it is. A state is sent when its hash changed. The app says it is
there by opening the port (DTR), each time that happens everything is sent anew.

- `tidal/editor/usb_mirror.*`: makes the stream (Tracker and desktop app).
- `core/tidal/tidal_editor.cpp` (`updateMirror`), `UsbImpl::serialSend`: the
  Tracker's end; `Scheduler::takeQueued / takeCut`: the notes.
- `apps/desktop/visuals.*`: reads it; the note clock; OSC. The PC's clock and the
  Tracker's are matched by the clock message that took the least time to come,
  of the last 8 seconds.
- `apps/desktop/projector.*`, `spout_out.*` + `spout/tc-spout.cpp`,
  `tracker_port.*`.

## Tested

- `make -C tidal test`: the notes sent are the notes played, through random
  evaluates, moves and hushes; a slow reader ends with the right screen.
- `make -C apps/desktop test`: a stand-in Tracker on a pseudo serial port: every
  note's OSC within about 3 ms of the note.
- The PowerShell script with PowerShell 7 on Linux, on that same port.
- `tc-spout.exe` in Wine: Spout's own library finds the sender, its size and
  format, and it leaves the list at the end. Wine can't share textures, so the
  picture has not been seen.

To do on the real things:

- [ ] Audio load and late notes of a busy set, with the mirror on and off.
- [ ] The time from a note to its OSC, and to TouchDesigner.
- [ ] The Tracker is found from WSL; pull the cable and put it back.
- [ ] Spout into TouchDesigner, with its see-through background.
