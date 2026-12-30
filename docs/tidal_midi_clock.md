# MIDI clock sync

The Tracker follows the clock of a drum machine, a DAW or another sequencer, or
sends its own. Original Tracker and Tracker Mini. Works on an
Original Tracker (user, 2026-12-30); not tried on a Mini yet.

## Settings (Config > MIDI)

| Item | What it does |
| :--- | :--- |
| Clock in | Internal, USB or MIDI In jack: the tempo and the beat come from there |
| Transport in | the same: Start, Stop, Continue and the song position come from there |
| Clock sync correction | plays earlier (+) or later (-) than the clock, in clock pulses (1/24 of a beat) |
| Clock out, Transport out | Off, USB, MIDI Out jack or both: what the Tracker sends |

The two "in" items work on their own: with only Clock in, the tempo and the
beat follow, but nobody says where bar 1 is; with only Transport in, the music
starts and stops from outside at its own tempo.

## What it does

- One cycle is a bar of 4 beats: 96 pulses, as Clock out has always sent.
- **Start** plays every block that plays from the first bar (cycle 0), on the first
  pulse after it. Start doesn't evaluate anything: press Play on the blocks first.
- **Stop** ends the notes and holds the music. Blocks evaluated meanwhile say
  "waits for MIDI Start" and play from the first beat after Start.
- **Continue** goes on where Stop was, or at the song position that was sent.
- Hush (Shift+Pattern) while it is held lets go: Play works by itself again.
- **setcps and a page's own tempo** do nothing while a clock comes in ("the tempo
  follows the MIDI clock"). The tempo shown is the clock's.
- **The clock goes away** (0.5 s without a pulse): the music goes on at the last
  tempo. The next Play sends the page's setcps again. When the clock comes
  back, the music moves to its nearest pulse.
- A Launch that waited for its bar plays from Start on.

## How it works

- `tidal/core/clock_follow.*` (portable; the audio interrupt runs it). Pulses are
  read once per audio block (2.9 ms). A straight line through the last 48 (2 beats)
  gives the tempo and where the clock is between pulses.
- What is queued isn't changed: the scheduler's own clock is. `step()` says how
  many of its blocks to play in each real one: 1, and now and then 0 or 2. Notes,
  their ends and Clock out move together, so a new tempo is heard at once.
- The main loop moves `setcps` along when it is 0.25 BPM or more off, so that
  `step()` has little to do and effects made for the tempo are right.
- Stop has the music queued again from cycle 0 (`Scheduler::restart`), so Start only
  has to let go. Start while it plays queues first: the first notes come late by
  that, and it catches up at up to twice the speed.
- While the music follows, Clock out sends what the Tracker plays, not the pulses
  that come in. Continue sends its Start on the next bar line.

## Numbers

From `testOutsideClock` (tests/test_scheduler.cpp), which plays the scheduler against a
made-up clock: 61 to 240 BPM, even or with pulses up to 2.9 ms off. The limits
it checks: notes within 1.6 blocks (4.6 ms) of an even clock and 2.2 blocks (6.4 ms)
of the worst one, none lost or doubled in 20 s; after a jump of up to 50 BPM within
1.9 blocks (5.5 ms) again 1.5 s later.

Flash, Original: 1,152 B (1,064 B free above the TrackerHead reserve), with
mtMidi.cpp and Editor::evaluate at -Os for it. Not measured yet: the delay
from the jack or USB to the sound, and computers' USB clocks.
