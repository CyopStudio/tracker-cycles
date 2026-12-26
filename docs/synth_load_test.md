# Synth load test (Tracker Mini)

Answers one question: how many synth engines and voices can a Mini run at once if the sequencer
and sample voices are not needed? It is a test image, not a firmware to play with. Everything is
behind `SYNTH_LOAD_TEST`, so a normal build is unaffected.

## Build

    make mini CUSTOM_DEFINES=-DSYNTH_LOAD_TEST MINI_POSTFIX=SynthLoad1

This gives `build/TrackerMini_SynthLoad1.ptf`. Make does not track flags: run `make clean` when
switching between a test build and a normal one.

## What it does

It starts by itself a few seconds after the project has loaded.

1. **Each engine alone.** One voice, every patch on the card, 0.25 s each. Gives the typical
   (median) patch, the heaviest patch and the worst single block.
2. **Together, typical patches.** Adds the engines one at a time up to 8 (one per tracker-cycles
   MIDI track), then voices one at a time, about 1 s per step. All engines get new notes in the
   same block, 4 times a second.
3. **Together, heaviest patches.** The same again.

A block is 128 samples (2902 us). "In budget" means that every block of a step took less than
2100 us, the point at which the stock firmware mutes its synths. A round ends when a block takes
more than 2600 us, when memory runs out, or when every engine has all its voices.

The result is on the screen and in `/synth_load.txt` on the SD card.

## Reading the result

- The rest of the stock audio chain (sample voices, delay, reverb, mixer) still runs. The `audio`
  column is the whole chain, on average, as a share of the block.
- Patches and voices live in external RAM, because 8 engines do not fit the internal heap. The
  stock firmware keeps them in faster internal RAM, so its cost per voice may be lower.
- The test uses the Sample Editor's buffer (the top of sample memory), so it needs a project with
  few samples.

## Where it lives

- `core/synth/SynthLoadTest.*`: the test, with no Tracker dependencies.
- `core/synth/SynthLoadTestDevice.*`: screen, report file and audio output on the Mini.
- `core/synth/SynthLoadTestHeap.*`: the external RAM heap, hooked into `operator new`.
- `util/synth_load_emu/`: runs the test with the real plugins in QEMU (`run.sh`). It checks the
  logic. Its times assume one instruction per clock cycle and are not Mini timings.
