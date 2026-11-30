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
