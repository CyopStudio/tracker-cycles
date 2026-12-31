# Changelog of Tracker Synths

## [Unreleased]

- CP303: a held note dies away in a fixed 3 to 4 seconds, as on a TB-303. Before, it stayed at full volume. Only the
  plugin file `CP303.psyn` changes; patches and firmware stay as they are.
- CP303: notes end as on a TB-303, in 16 ms: 8 as loud as before, then a fade of 8. Before, they stopped in 4.
- CP303: a tie for single steps, on the Slide effect (`d`, CC 105 or 88). It has four ranges now: 0 normal, 32 tie,
  64 slide, 96 slide and tie. A tie holds a note past Gate Len until the next note or a note off. Patterns with a
  slide above 95, such as 127, tie as well now: use 64 for a slide only.

## [1.2.0] - 2026-12-31

There is no 1.1: the version now matches Tracker Cycles, because the two are a pair. Played on a Mini in test versions,
not tried on a Tracker+ yet.

- On a synth's screen, the arrow keys move between the values in the pictures, and the value buttons
  change them: oscillators, filter, sends, envelopes, LFOs and drums. Up and Down no longer change
  the value there; Shift + Up / Down does.
- The filter picture also shows the envelope amount, and the LFOs the name of their wave.
- A change to cutoff or resonance now also marks the setup as changed.
- A new engine, CP303, with 11 patches and a tracker-cycles file: a 303 with one voice, slides and accents, made
  after the SuperCollider synth `tb303`. It is one file on the SD card and also plays without this update.
- The CP303 has slide, accent and octave as macros, for the steps of a pattern.
- Over MIDI, the CP303's slide, accent and octave (CC 105 to 107, or 88 to 90) only count for the note they come
  with. The next note without them is normal again.
- The CP303 has a gate length, Gate Len (CC 91): 5 to 100 % of a step, by the MIDI clock, or Full.
- The CP303 has its own pictures on the synth's screen: filter sweep, accents and slide, drive, and unit.
- A new engine, CPiano, with 11 patches and a tracker-cycles file: SuperDirt's `superpiano`, samples included, with
  a pedal, and pictures of its own on the synth's screen. It also plays without this update.
- DRMS has its own screen: its nine drums with tuning, decay and level, the chosen drum's own values, and the kit's.
  The button for the test note plays the chosen drum. DRMS itself isn't included.
- Leaving USB storage mode no longer freezes after a synth with very many parameters was added or
  changed on the card.
- More memory for synth plugins (3 MB, from 1.9), so that CPiano fits next to DRMS and the others. Before, it
  could be silent, without a screen and with "Error loading patch". Sample memory is 1.1 MB smaller for it.
- A synth that can't be loaded now says why.
- A new engine, CX7, with 14 patches, a tracker-cycles file and its own pictures on the synth's screen: FM with six
  operators, which plays a DX7's voices. A page in `synth-plugin-sdk/tools` makes patches of its `.syx` banks. A 33rd
  algorithm lets every operator go to every other one, as in SuperDirt's `superfm`.
- CP303, CPiano and CX7 were TB303, PIANO and DX7 in test versions. Setups with those names load them. They also play
  in the normal Community Edition firmware, there with CX7 on one of the three synth tracks only.

## [1.0.0] - 2026-12-27

First release, for the Tracker+ and the Tracker Mini, built on Polyend Tracker Community Edition
1.1.0. It was developed on a Mini and hasn't been tried on a Tracker+ yet.

- Eight synth engines at once, each on its own MIDI channel, over MIDI and USB MIDI. Every slot can
  have any engine on the SD card.
- A mixer with levels, meters, patches, notes and reverb and delay sends, with mute and solo.
- A screen for each synth: waveform, filter, sends, envelopes and LFOs, and the main controls.
- The Community Edition's patch browser and patch editor.
- Named setups: all slots, the changes to their patches, and the reverb, delay, limiter and EQ.
- Notes, velocity, pitch bend, pressure, program changes and CCs for nearly every parameter.
- MIDI identities for tracker-cycles, so that its MIDI blocks play the engines by name.
