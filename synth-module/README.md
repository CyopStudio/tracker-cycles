# Tracker Synths

A free firmware that turns the Polyend Tracker+ or Tracker Mini into a sound module: eight synth engines at once,
each on its own MIDI channel. Play it from [tracker-cycles](https://github.com/CyopStudio/tracker-cycles)
by engine name, or from any MIDI sequencer.

It replaces the sequencer and sampler while it is installed. Going back is a normal firmware update.

| Device | File | Status |
| --- | --- | --- |
| Tracker Mini | `TrackerMini_Synths_1.0.0.ptf` | developed and played on a Mini |
| Tracker+ | `TrackerPlus_Synths_1.0.0.ptf` | same code, **not tried on a Tracker+ yet** |

It doesn't run on the Original Tracker, which has no synth engines.

## Install

1. Back up the SD card.
2. Copy the file **for your device** to `/Firmware/` on the card.
3. Unzip `Tracker_Synths_SD_Card.zip` and copy its `System` folder to the root of the card. It has
   the engines and patches. A card that is set up for Community Edition 1.1 has them already.
4. On the device: **Config → Firmware → Firmware update**, choose the file and confirm. Afterwards
   Config → Firmware shows `1.0.0 Synths`.

To go back, install a Community Edition or Polyend firmware the same way. If the device doesn't start,
see [Emergency Recovery](../README.md#4-flashing-on-hardware--emergency-recovery).

## Play it

Connect MIDI to it by cable or USB. At first the engines are on these channels:

| Engine | ACD | CHIP | DIRT | FAT | PERC | PHZ | VAP | WTFM |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Channel | 7 | 9 | 11 | 12 | 13 | 14 | 15 | 16 |

**From tracker-cycles** (1.1 or newer): copy the `Midi` folder of `Tracker_Synths_MIDI_Files.zip` to
`/Tidal/` on **the Original Tracker's** SD card. Then:

```haskell
m1 $ n "0 3 7" # s "acd" # cutoff 40
m2 $ drum "bd*4" # s "perc"
```

## Main controls

The value buttons are `++`, `+`, `-` and `--` on the Mini, and the jog wheel on the Tracker+.

- Mixer: a screen button chooses a synth, the value buttons change its level.
- **Instr + a screen button** opens a synth; Instr alone goes back.
- **Centre button** (Tracker+: **Play**): plays a note while you hold it. The value buttons transpose it.
- **Note + the value buttons**: number of voices.
- **Delete / Insert + a screen button**: mute / solo.
- **Shift** on the mixer: Save, Notes off, Save as and Load, for whole setups.
- Tracker+: the pads play the synth that is selected.

Everything else, with the CC numbers: [docs/synth_module.md](../docs/synth_module.md).

## Limits

- About 10 voices in total are safe. Measured on a Mini, gaps start at 14, and 13 with reverb and
  delay is the limit. The `late` counter at the top right counts them.
- Loading a setup stops the sound, and drops changes that weren't saved without asking.
- The `*` for unsaved changes doesn't notice the reverb, delay, limiter and EQ settings.
- A note can come up to about 12 ms late when many start at once.

## The CP303 engine

A ninth engine, a 303 with slides and accents. It isn't one of the first eight: open a synth, then More >
Engine > CP303. How to play it: [docs/synth_module.md](../docs/synth_module.md#cp303).

## The CPiano engine

The piano that SuperDirt plays as `superpiano`, with its samples in one plugin file, 11 patches and up to 8
notes at once: [docs/synth_module.md](../docs/synth_module.md#cpiano).

## The CX7 engine

FM with six operators, up to 8 notes at once. It plays the voices of a DX7: the page
[cx7_banks.html](../synth-plugin-sdk/tools/cx7_banks.html) turns `.syx` banks into patches. How to play it:
[docs/synth_module.md](../docs/synth_module.md#cx7).

## Licence and credits

Built on [Polyend Tracker Community Edition](https://github.com/polyend/tracker-ce) by Polyend and
contributors, under its [licence](../LICENSE): free to use, also on stage; don't sell builds. The
factory engines (`ACD`, `DIRT`, `FAT`, `PERC`, `PHZ`, `VAP`, `WTFM`) are Polyend's, unmodified, with
[their own licence](../synth/prebuilt/LICENSE-PROPRIETARY.txt). Not affiliated with Polyend.

The diode ladder of `CP303` was matched by measuring TBFF, a SuperCollider plugin by M. Josiah Sytsma
(GPL-3). None of its code is used.

`CPiano` is mda Piano by Paul Kellett, with its samples, from the
[JUCE version](https://github.com/hollance/mda-plugins-juce) by M.I. Hollemans. Both are under the MIT license,
which is in [piano_dsp.h](../synth-plugin-sdk/engines/piano_dsp.h).

`CX7` is based on msfa by Google and Pascal Gauthier, the engine in [Dexed](https://github.com/asb2m10/dexed),
under the [Apache License 2.0](../synth-plugin-sdk/engines/LICENSE-APACHE-2.0.txt). Its patches are our own. DX7 is a
trademark of Yamaha, who have nothing to do with this.
