# Changelog of Tracker Synths

## Unreleased

- A new engine, TB303, with 11 patches and a tracker-cycles file: a 303 with one voice, slides and accents, made
  after the SuperCollider synth `tb303`. It is one file on the SD card and needs no new firmware. It
  hasn't been played on a Mini or a Tracker+ yet.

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
