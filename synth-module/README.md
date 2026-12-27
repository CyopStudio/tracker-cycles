# Tracker Mini Synths

A free firmware that turns the Polyend Tracker Mini into a sound module: eight synth engines at once,
each on its own MIDI channel. Play it from [tracker-cycles](https://github.com/CyopStudio/tracker-cycles)
by engine name, or from any MIDI sequencer.

It replaces the Mini's sequencer and sampler while it is installed. Going back is a normal firmware
update. It runs on the **Tracker Mini only**.

## Install

1. Back up the Mini's SD card.
2. Copy `TrackerMini_Synths_1.0.0.ptf` to `/Firmware/` on the card.
3. Unzip `TrackerMini_Synths_SD_Card.zip` and copy its `System` folder to the root of the card. It has
   the engines and patches. A card that is set up for Community Edition 1.1 has them already.
4. On the Mini: **Config → Firmware → Firmware update**, choose the file and confirm. Afterwards
   Config → Firmware shows `1.0.0 Synths`.

To go back, install a Community Edition or Polyend firmware the same way. If the Mini doesn't start,
see [Emergency Recovery](../README.md#4-flashing-on-hardware--emergency-recovery).

## Play it

Connect MIDI to the Mini by cable or USB. At first the engines are on these channels:

| Engine | ACD | CHIP | DIRT | FAT | PERC | PHZ | VAP | WTFM |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Channel | 7 | 9 | 11 | 12 | 13 | 14 | 15 | 16 |

**From tracker-cycles** (1.1 or newer): copy the `Midi` folder of `TrackerMini_Synths_MIDI_Files.zip` to
`/Tidal/` on **the Tracker's** SD card. Then:

```haskell
m1 $ n "0 3 7" # s "acd" # cutoff 40
m2 $ drum "bd*4" # s "perc"
```

## Main controls

- Mixer: a screen button chooses a synth, the value buttons change its level.
- **Instr + a screen button** opens a synth; Instr alone goes back.
- **Centre button**: plays a note while you hold it. The value buttons transpose it.
- **Note + the value buttons**: number of voices.
- **Delete / Insert + a screen button**: mute / solo.
- **Shift** on the mixer: Save, Notes off, Save as and Load, for whole setups.

Everything else, with the CC numbers of all parameters: [docs/synth_module.md](../docs/synth_module.md).

## Limits

- About 10 voices in total are safe. Measured on a Mini, gaps start at 14, and 13 with reverb and
  delay is the limit. The `late` counter at the top right counts them.
- Loading a setup stops the sound, and drops changes that weren't saved without asking.
- The `*` for unsaved changes doesn't notice the reverb, delay, limiter and EQ settings.
- A note can come up to about 12 ms late when many start at once.

## Licence and credits

Built on [Polyend Tracker Community Edition](https://github.com/polyend/tracker-ce) by Polyend and
contributors, under its [licence](../LICENSE): free to use, also on stage; don't sell builds. The
factory engines (`ACD`, `DIRT`, `FAT`, `PERC`, `PHZ`, `VAP`, `WTFM`) are Polyend's, unmodified, with
[their own licence](../synth/prebuilt/LICENSE-PROPRIETARY.txt). Not affiliated with Polyend.
