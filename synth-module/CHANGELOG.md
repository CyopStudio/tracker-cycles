# Changelog of Tracker Synths

## [Unreleased]

- On a synth's screen, the arrow keys move between the values in the pictures, and the value buttons
  change them: oscillators, filter, sends, envelopes, LFOs and drums. Up and Down no longer change
  the value there; Shift + Up / Down does.
- The filter picture also shows the envelope amount, and the LFOs the name of their wave.
- A change to cutoff or resonance now also marks the setup as changed.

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
