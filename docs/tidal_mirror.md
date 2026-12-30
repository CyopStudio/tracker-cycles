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

## Starting it

```
apps/desktop/build/tidal-desktop --tracker     a Tracker on the USB cable
apps/desktop/run.sh my.tidal                   the desktop app: Ctrl+Shift+E opens the same page
```

Both open a page with a small picture of the code and

- **Projector**, **Spout**, **OSC**: Start / Stop, with the display, the size, the
  address and port. All three can run together.
- **Steps light**: how long before the note, 30 ms at first, for a projector or
  screen that shows it late. `-` and `+` (or the mouse wheel once it is chosen)
  go by 5 ms.
- **OSC goes**: the same for the notes and the clock, "on the note" at first.

It remembers all of it but what was started. The Tracker needs the firmware of
the same version as the app. Pulling the cable restarts the Original (it is its
power): the app keeps the last code on the projector, says it waits, and goes on
by itself with what the Tracker shows once it is back. With
`--tracker` closing the page ends the app; in the editor what was started goes
on. In the projector's window a double click or F11 is full screen and back;
with `--tracker` Esc closes it.

The same as options, to start without the page's buttons:

| Option | |
| :--- | :--- |
| `--tracker-port PORT` | the Tracker's port, if it isn't found (`COM5` in WSL, `/dev/ttyACM0`) |
| `--projector` | open the projector view at the start. `--tracker --no-projector`: no windows at all |
| `--osc [HOST:]PORT` | send OSC. Without a host: this PC, in WSL the Windows side |
| `--osc-delay MS` | notes and clock later, or up to about 150 ms earlier (`-50`) |
| `--light-early MS` | the steps before the note |
| `--spout` | the view as a Spout sender |
| `--spout-size 1280x720`, `--spout-name NAME` | default 1920x1080, "Tracker Cycles" |

## Perform mode

What Moves and Time do to a track is shown in its code, on a dark blue-green
ground: `d1 $ ply 2 $ s "bd*4" # cutoff 900`, from the moment it is heard (a
drop: from its cycle on). The lines below move down. A track that plays from
another page isn't shown: the mirror has the code of the page the Tracker shows.

In WSL a hidden PowerShell reads the port on the Windows side, so nothing has
to be passed through (no usbipd). Only one program can have the port open.

Spout needs `apps/desktop/build/tc-spout.exe`, a small Windows program that the
app starts from WSL too: `sudo apt install g++-mingw-w64-x86-64`, then
`make -C apps/desktop`. Its colours have the alpha multiplied in, as
TouchDesigner expects.

## OSC

Every message has one value, so an OSC In CHOP makes one channel of each, called
as its address. (Several values in one message would be `d11`, `d12`, `d13`: the
CHOP puts a number behind the name.) Texts are for an OSC In DAT.

`X` is the track: `d1` .. `d8` the sample tracks, `m1` .. `m8` the MIDI ones. A
**pulse** is 1, then 0 after 40 ms.

| Address | Value | When |
| :--- | :--- | :--- |
| `/tc/trig/X` | pulse | a note sounds; what follows about it is there already |
| `/tc/note/X` | the last note, 60 = the sample's own pitch; MIDI: the MIDI note | a note |
| `/tc/count/X` | notes so far | a note |
| `/tc/sound/X` | text: the instrument; MIDI: `midi1` (its channel) | a note |
| `/tc/volume/X` | 0..1 (MIDI: velocity) | a note |
| `/tc/length/X` | seconds, 0 = plays out | a note |
| `/tc/fx/X/NAME` | the value | a note, for each effect in it, by its name in the code. Hz: `cutoff` `hcutoff` `bandf`. Seconds: `attack` `release` `delaytime`. 4..16: `crush`. 0..1: `resonance` `pan` `room` `size` `delay` `delayfeedback` `shape` `begin` `end`. Also `slice`, `reverse`; MIDI: `cc74` ..., `midibend` -1..1, `miditouch`, `progNum` |
| `/tc/cycle`, `/tc/phase`, `/tc/cps` | cycle, place in it 0..1, cycles per second | 50 a second |
| `/tc/playing/X`, `/tc/muted/X`, `/tc/solo/X` | 1 / 0 | on a change |
| `/tc/code/X` | text: the block's code on the page shown, "" = none | on a change |
| `/tc/moves/X` | text: perform mode's code around it, `silence` in its place, "" = none | on a change |
| `/tc/eval/X`, `/tc/refused/X` | pulse | Play: accepted / refused |
| `/tc/move` | pulse | a move goes on or off |
| `/tc/move/code`, `/tc/move/tracks`, `/tc/move/cycle` | text, text (`d1 d3`), the cycle it starts at (0 = at once) | just before that pulse |
| `/tc/drop` | pulse | a drop's cycle comes |
| `/tc/lit/X` | text: the step; `/tc/lit/X/line`, `/tc/lit/X/column` | its note sounds |
| `/tc/line/N` | text: line N of the screen as it is, moves and what is being typed too | on a change |
| `/tc/cursor/line`, `/tc/cursor/column`, `/tc/cursor/length` | characters selected, 0 = between two | on a change |
| `/tc/page`, `/tc/page/name` | number, text | on a change |
| `/tc/menu`, `/tc/menu/item` | text: title, the item chosen; "" = closed | on a change |
| `/tc/message`, `/tc/message/error` | text, 1 = an error | on a change |
| `/tc/perform` | 1 = perform mode is open | on a change |
| `/tc/button/NAME` | 1 down / 0 up: `play`, `s1` .. `s8` the Screen keys, `song` ... | in the code editor |
| `/tc/pad/N` | 1 / 0, N 1..48 | in the code editor |
| `/tc/wheel` | clicks, + or -, then 0 | in the code editor |
| `/tc/shift` | 1 = held with the last key | in the code editor |
| `/tc/load`, `/tc/voices` | audio load %, notes sounding | 25 a second (the desktop app: 0) |

Lines and columns count from 1, lines from the top of the screen. Pages, tracks,
code and moves are also sent every 10 seconds, for visuals that were started
later.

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
- Power off (`PlatformImpl::setPowerMode`): once the external RAM is off, all
  interrupts are off and the main loop doesn't go on. It used to finish its pass:
  with a program on the port the mirror then sent a packet, which turned the
  interrupts on again, and the Tracker didn't wake up until its cable was pulled.
- On other screens and in perform mode the code isn't drawn by the Tracker, so
  it is laid out for the mirror 10 times a second.

3.6 KB of flash, 12 KB of SDRAM.

## When the steps light

The Tracker redraws its lit steps at most 25 times a second, and then they
still have to be sent and shown: that was late to see. So a note now says which
steps it is, in the message that comes up to 250 ms before it sounds, and the app
lights them by the note's own time, or before it for a slow projector. (A step
in a `let`, and one of a block that isn't its track's playing one, still lights as
the Tracker shows it.)

## The stream

`tidal/editor/usb_mirror.h` has the messages. The Tracker's Entry (48 bytes per
note) goes as it is. A state is sent when its hash changed. The app says it is
there by opening the port (DTR), each time that happens everything is sent anew,
with the moves that are on.

- `tidal/editor/usb_mirror.*`: makes the stream (Tracker and desktop app).
- `core/tidal/tidal_editor.cpp` (`updateMirror`), `UsbImpl::serialSend`: the
  Tracker's end; `Scheduler::takeQueued / takeCut`: the notes.
- `apps/desktop/visuals.*`: reads it; the note clock; OSC. The PC's clock and the
  Tracker's are matched by the clock message that took the least time to come,
  of the last 8 seconds.
- `apps/desktop/show_page.*` (the page and its settings), `projector.*`, `spout_out.*` + `spout/tc-spout.cpp`,
  `tracker_port.*`.

## Tested

- `make -C tidal test`: the notes sent are the notes played, through random
  evaluates, moves and hushes; a slow reader ends with the right screen.
- `make -C apps/desktop test`: a stand-in Tracker on a pseudo serial port: every
  note's OSC within about 3 ms of the note, steps lit within about 3 ms of it, 50
  ms early when set so; moves in the code, also for a listener that comes later. The
  stand-in restarts while it plays: found again, nothing of before is left.
- The PowerShell script with PowerShell 7 on Linux, on that same port.
- `tc-spout.exe` in Wine: Spout's own library finds the sender, its size and
  format, and it leaves the list at the end. Wine can't share textures, so the
  picture has not been seen.

On a real Tracker with the app in WSL (2026-12-30, the first version): it is
found, the view works, and the audio is as without it.

To do on the real things:

- [ ] The time from a note to its OSC, and to TouchDesigner.
- [ ] Switch it off and on with the app running, also while it plays.
- [ ] Restart the Tracker (or pull its cable) with the app running: it goes on by
      itself, in WSL too.
- [ ] Spout into TouchDesigner, with its see-through background.
