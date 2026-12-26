# Synth load test (Tracker Mini)

Answers one question: how many synth engines and voices can a Mini run at once if the sequencer
and sample voices are not needed? It is a test image, not a firmware to play with. Everything is
behind `SYNTH_LOAD_TEST`, so a normal build is unaffected.

## Build

    make mini CUSTOM_DEFINES=-DSYNTH_LOAD_TEST MINI_POSTFIX=SynthLoad2

This gives `build/TrackerMini_SynthLoad2.ptf`. Make does not track flags: run `make clean` when
switching between a test build and a normal one.

## Test 1 (measured on a Mini)

`synth_load_results_1.txt` has the full result. Every engine alone, then engines added one by one
with a note on all of them in the same block.

- One voice costs 131 to 209 us of a 2902 us block with a typical patch, depending on the engine.
- 6 engines with one voice each kept every block inside the stock 2100 us budget. 7 had a worst
  block of 2270 us (typical patches) or 2521 us (heaviest). 8 went over 2600 us on the first block.
- 7 engines together cost 1576 us, but their solo times add up to about 1126 us.

The voices are small (1.5 to 7 KB in the emulator), but each plugin is 50 to 140 KB of code and
tables in external RAM, and the CPU has a 32 KB instruction cache. Reloading code each time the CPU
moves on to the next engine is the likely cause of the extra cost. Test 2 checks that.

## Test 2

It starts by itself a few seconds after the project has loaded. Each round adds engines one at a
time, one voice each, and then voices one at a time, about 1 s per step.

| Round | Engines | What changes |
|---|---|---|
| A | 8, typical patches | nothing: the same as test 1, but it carries on after a late block |
| B | 8, typical patches | patches and voices in internal RAM, as far as they fit (96 KB) |
| C | 8, typical patches | B, and notes that arrive together start over 4 blocks (up to 8.7 ms late) |
| D | 8, typical patches | C, and an engine renders 2 blocks in a row, every second block |
| E | 8, typical patches | C, and an engine renders 4 blocks in a row, every fourth block |
| F, G | 8, heaviest patches | D and E again |
| H | 4 engines, each loaded twice | C, to see what sharing code is worth |
| I, J | 4 engines, more voices | chords: A and D again |

D and E reload each engine's code less often. The price is latency: a note can wait one more block
(2.9 ms) in D, and three (8.7 ms) in E.

The 4 engines are ACD, FAT, VAP and WTFM. The patches are the typical and heaviest ones of test 1.

"Behind" is worked out from the measured blocks: how far the synths would fall behind if they got
2600 us of every block. With one extra block of buffering, up to 2600 us is inaudible.

The result is on the screen and in `/synth_load.txt` on the SD card.

### Result (measured on a Mini)

`synth_load_results_2.txt` has the full result. Engines / voices that fit, with every block inside
the limit:

| Round | 2100 us (stock) | 2600 us |
|---|---|---|
| A, as test 1 | 6 / 6 | 7 / 7 |
| B, fast memory | 6 / 6 | 8 / 8 |
| C, and spread notes | 8 / 8 | 8 / 12 |
| D, and 2 blocks at a time | 8 / 10 | 8 / 14 |
| E, and 4 blocks at a time | 8 / 12 | 8 / 14 |
| F, as D, heaviest patches | 8 / 8 | 8 / 12 |
| G, as E, heaviest patches | 8 / 8 | 8 / 12 |
| I, chords on 4 engines, as A | 4 / 8 | 4 / 11 |
| J, chords on 4 engines, as D | 4 / 14 | 4 / 18 |

8 engines with one voice each cost 1990 us on average in A, 1806 in B, 1534 in D and 1334 in E.
D is the best trade: E adds little inside 2600 us, for 5.8 ms more latency.

## Reading the result

- The stock audio chain still runs, except for the reverb, whose memory the test borrows. The
  `audio` column is the whole chain, on average, as a share of the block.
- The test also uses the Sample Editor's buffer (the top of sample memory), so it needs a project
  with few samples.

## Where it lives

- `core/synth/SynthLoadTest.*`: the test, with no Tracker dependencies.
- `core/synth/SynthLoadTestDevice.*`: screen, report file and audio output on the Mini.
- `core/synth/SynthLoadTestHeap.*`: the test's memory, hooked into `operator new` and into the
  plugin host's allocator.
- `util/synth_load_emu/`: runs the test with the real plugins in QEMU (`run.sh`). It checks the
  logic. Its times assume one instruction per clock cycle, with no caches, so they are not Mini
  timings.
