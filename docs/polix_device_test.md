# tracker-polix — on-device test (Phase 2: first MIDI out)

Image: `build/PolyendTracker_Polix_1.0.0.ptf` (`make original TOOLCHAIN=…`). Copy it to `/Firmware/` on the SD card
and flash it from **Config > Firmware > Firmware update**. Also copy `sd-card/System/Text/config_hints.txt` to
`/System/Text/` so the new Config items have help text.

There is no Polix screen yet (that comes in Phase 3). Polix plays a built-in demo sequence:
* **TRK 1:** C minor pentatonic, 8 stages, with mixed pulse counts and gate types, a ratchet, and a slide.
* **TRK 2:** the same stages as a pendulum at half speed, an octave down, with an accumulator on stage 1.

## Setup
1. Connect a synth (or a MIDI monitor on a computer) to the Tracker's USB or MIDI jack.
2. Go to **Config > Polix MIDI**:
   * **Polix run:** On
   * **MIDI out port:** USB + jack (default)
   * **Track 1 channel / Track 2 channel:** 1 and 2 (default)
   * **0 V = MIDI note:** 24 by default (pitch C0 is sent as note 24). Change it to suit your converter or synth.
   * **Pitch bend range:** 2 by default. It must match the receiving synth or converter.
3. Press **Play** (any pattern, even an empty one).

## What to check
| # | Action | Expected |
|---|---|---|
| 1 | Play with Polix run = On | Notes on ch 1 (one per 16th-note pulse; some stages longer) and ch 2 (half speed, an octave lower). |
| 2 | Stop | All Polix notes stop (no stuck notes). |
| 3 | Play, then set Polix run Off while playing | Polix stops on the next step, and the pattern keeps playing. |
| 4 | Set it back to On while playing | Polix starts from its first stage on the next step, in time with the pattern. |
| 5 | Change the tempo | Polix follows it. |
| 6 | Config > MIDI > Clock in = USB or jack, with an external clock and start | Polix follows the external clock (6 MIDI clocks per step). |
| 7 | TRK 1 stage 8 slides | With Track 1 slide = Pitch bend: a pitch-bend glide into stage 8 (needs a matching bend range). With CCs: set a slide CC, which sends 127 on the slid note and 0 otherwise. |
| 8 | Set the Track 2 channel to Off | Only ch 1 plays. |
| 9 | Reboot | Polix MIDI settings are kept, and the other Config settings are unchanged. |
| 10 | Pattern playback and sample voices | Unchanged; no audio dropouts. |

Please report: anything stuck, notes out of time with the pattern, MIDI flooding on the 5-pin jack, and how the slides feel.

## Known limits of this build
* No Polix UI yet: the demo preset is fixed and is not saved.
* No clock, transport, OUT A/B, MX or AUX mirroring yet (Phase 8). The tracker's own MIDI clock out still works.
* Rest Pitch = Update cannot be heard over MIDI (MIDI has no pitch without a note).

---

# Phase 3: the Polix screen (Shift + Pattern), first cut

Flash the new `build/PolyendTracker_Polix_1.0.0.ptf`.

**Open it:** hold **Shift** and press **Pattern** (from any screen). **Pattern** alone goes back to the pattern editor, and
the other module buttons work as usual.

**Screen:**
* The two rows of 8 boxes are TRK 1 and TRK 2. Each box shows:
  * the stage note
  * the pulse count and gate type
  * the value of the current EDIT lane
* The playing stage is orange, and the selected stage has a blue frame.
* Skipped stages show an "x". Stages outside the LEN range are dimmed.

**Screen buttons:** TRK 1 · TRK 2 · < Lane · Lane > · Run: On/Off · Reset

**Pads** (columns 1-8 = stages 1-8; the top row is assumed to be row 1, so please tell me if it's upside down):
| Row | What | Tap | Hold pad(s) + jog |
|---|---|---|---|
| 1 (top) | pitch "slider" | select the stage | move by scale degrees (Shift = octaves) |
| 2 | pulse count | +1 (8 → 1) | up/down |
| 3 | gate type | Hold → Multi → Single → Rest | up/down |
| 4 | current EDIT lane of the selected track | toggle (Slide, Skip, CV gate) | change the value |

* Jog with no pad held: edits the EDIT lane of the selected stage (Left/Right pick the stage, Up/Down pick the lane).
* **Delete:** clears the lane value of the selected (or held) stages.
* **Play:** tracker play/stop (Shift = song).
* Pad brightness shows the values; on row 1 the playing stage is full brightness.

**Please check:**
* Does Shift+Pattern open the screen from every screen, including the pattern editor and the file browser?
* Are the pad rows oriented as described?
* Does the jog feel right, or is it too slow or too fast for sliders?
* Are the screen and the pads readable and responsive while playing?
* Anything that crashes or freezes.

---

# Phase 4: Track and Global pages

**Screen buttons are new:** TRK 1 · TRK 2 · **Stages** · **Track** · **Global** · Run · Reset · *EDIT lane* (Stages page; Shift = back).
Order and Direction moved to the Track page.

**Track page** (for the selected track): Up/Down pick a row (Shift = a page at a time), the jog changes it (Shift = big steps), and
Delete resets it. The rows:
* **ORDER:** play order, direction
* **LEN:** stages, offset, pulses (Auto / 1-64)
* **DIV:** clock div /1-64, pulse count div /1-8
* **SWING:** 50-78 %
* **SLIDE:** amount, type (Analog / Tempo / Acid)
* **GATE:** gate length (1-99 %, Hold), gate scale
* **TRACK (Track Menu):** transpose, slider octaves, slider dir, pulse count (Switch / 1-8), gate type (Switch / Single / …+Rst), gate
  stretching, ratchet mode, rest pitch, global reset, velocity, mute
* **LIM:** positive / negative limit, mode, order, polarity, reset
* **TYPE:** CV type

**Global page:** scale (49 factory, then user 1-1…10-10), root, bottom pitch (Root / C…B), total pulses (-- / 1-1024).

Pads keep editing stages on every page. While you're on a list page, the pads only redraw the playhead.

**Please check:**
* Does every row change what you hear?
  * Swing.
  * Clock div on TRK 2 against TRK 1.
  * LEN pulses (for example 5 against 8 stages).
  * Gate length "Hold", and gate stretching with ratchets.
  * Scale / root / bottom pitch on the notes shown on the Stages page.
* Is the list readable?
