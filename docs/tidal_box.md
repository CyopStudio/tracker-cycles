# The TrackerHead box in Config

Config > TrackerHead looks after a TrackerHead box (the Raspberry Pi one) on the
Original Tracker's USB cable, without its settings page or a phone.

| Row | |
| :--- | :--- |
| Box | its version, or "not connected" |
| Keyboard | connected, off or asleep, searching |
| Pair a keyboard | forgets the keyboard and looks for another one |
| MIDI controller | the Bluetooth MIDI controller that is connected, or how many |
| Pair a controller | looks for one more (up to three, next to the keyboard), or forgets all |
| Wi-Fi | On / Off. The keyboard and the knobs work without it |
| Network | the Wi-Fi network it is on, or its own |
| Switch off | before its power is taken away, if the box's card isn't protected |

Needs box software 0.4.0 or newer. With Wi-Fi off, holding any knob of the box while
the box starts turns it on again, for when this menu can't be reached.

A controller's messages come in over USB as they are. Tracker Cycles uses its CCs
(Config > MIDI > CC in) and writes its notes into the `"..."` at the cursor (tidal_typing.md). CCs 20-22 and 102-117 on channel 16 are
the box's own, so it drops those from a controller.

## Messages

SysEx over USB, with the id for private use (7D), then "TH". The box's side is in the
TrackerHead repo (pi-box/src/tracker_link.*): change both or neither.

| | Bytes between F0 and F7 |
| :--- | :--- |
| Tracker asks | `7D 54 48 01`, twice a second while this section is open |
| Box answers | `7D 54 48 41`, flags (bit 0: Wi-Fi is on), then version, keyboard, network and MIDI controller as ASCII, each ending with 00 |
| Tracker commands | `7D 54 48 02`, what, value: 1 = Wi-Fi (0 / 1), 2 = pair (1), 3 = switch off (1), 4 = MIDI controllers (1 = look for one more, 0 = forget all) |

The box never sends anything by itself, and the Tracker nothing while the section is
closed. SysEx and not control changes, so that a pattern on MIDI channel 16 can't
switch the box off. No answer for 2 seconds means "not connected".

## Code

- `tidal/editor/box_link.*`: the messages, portable (tests/test_box_link.cpp)
- `mtMidi.cpp`: sends them in the audio interrupt, between the notes
- `configMenu.cpp`: the rows

Not on the Mini yet.
