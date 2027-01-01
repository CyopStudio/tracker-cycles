# Synth module

A firmware for the Tracker+ and the Tracker Mini that turns them into a sound module: eight synth engines at once, each
on its own MIDI channel. The sequencer, the sample voices, the pattern editor and the projects are
switched off. It is made to be played by tracker-cycles from its MIDI blocks (`m1` to `m8`), by
engine name, but any MIDI sequencer can play it.

**Status:** developed and played on a Mini. The Tracker+ has the same processor and engines and its own
keys, but hasn't been tried yet.

Released as [Tracker Synths](../synth-module/README.md), which also says how to install it. The
versions are in its [changelog](../synth-module/CHANGELOG.md).

## Build

```
make synths    # build/TrackerPlus_Synths_<version>.ptf and build/TrackerMini_Synths_<version>.ptf
```

`make clean` first when you change between this and the normal firmware. The version is
`SYNTHS_VER_*` in `version.mk`. Everything is inside `#ifdef SYNTH_MODULE`, so
the normal firmware stays as it was.

The SD card needs the `System/Synths` folder of the Community Edition's card content: the
engines and patches are loaded from there. To go back, flash any other firmware from Config.

## Engines

| Name | Channel | First patch | Good for |
| --- | --- | --- | --- |
| `acd` | 7 | Kaini | basses and leads |
| `chip` | 9 | Spooky | chip sounds |
| `dirt` | 11 | 80bass | distorted basses |
| `fat` | 12 | Mice Brass | thick, detuned sounds |
| `perc` | 13 | BrainPrance | drum kit |
| `phz` | 14 | Clocktowers | phase distortion |
| `vap` | 15 | Bladerunner | virtual analogue pads and leads |
| `wtfm` | 16 | Scanner Darkly | FM |

That is how it starts. Every slot can have any engine of the SD card, also one that another slot
has. OXIDE isn't among the first eight, because it plays samples, and neither are
[CP303](#cp303), [CPiano](#cpiano) and [CX7](#cx7).

These three were TB303, PIANO and DX7 at first. Setups with those names load them. Patches that you saved
yourself have to move to the folders with the new names, in `System/Synths/Patches`.

### In the normal Community Edition firmware

CP303, CPiano and CX7 are plugins as the others, so the normal firmware for the Tracker+ and the Mini loads them
too: copy their `.psyn` files to `System/Synths` and their patch folders to `System/Synths/Patches`. This was tested in
an emulator with the plugin host of CE's main branch (24e7d40), not on a device. One difference counts:

- The normal firmware keeps patches in its internal memory, 135 KB for everything. A patch takes 7 KB (CP303), 4 KB
  (CPiano), 26 KB (CX7), or 7 to 15 KB (the engines that come with it). **Use CX7 on one of the three synth tracks
  only.** Three of them ran out of memory in the test, which stops the firmware, and two come close.
- Tracker Synths keeps them in the external memory, so there CX7 can be on every synth.

## From tracker-cycles

This needs a tracker-cycles firmware that has MIDI identities. Copy the files of
[`synth-module/Midi/`](../synth-module/Midi) to `/Tidal/Midi/` on **its** SD card, and connect its
MIDI out to the module (a MIDI cable, or USB through a host). Then:

```haskell
m1 $ n "0 3 7" # s "acd" # cutoff 40
m2 $ drum "bd*4" # s "perc" # bddecay 80
m3 $ n "c'maj e'min" # s "vap"
m4 $ n "0" # s "wtfm" # progNum 12
```

- Any of the eight blocks can play any engine; `s` picks the channel.
- If you change a channel on the module, change the `channel` line of that file as well.
- `# progNum N` loads the patch with that number on the module's screen. It takes a moment, and the
  engine's notes wait for it, so change patches in a gap.
- Values go from 0 to 127 over the whole range of a parameter. Parameters with named steps take
  the step's number (`# ftype 1`).
- `# room 60` and `# delay 40` set the reverb and delay sends of the engine. On `perc` each drum also
  has its own, set in the patch, and this scales them.
- A parameter without a name in the tables below: `# ccn 90 # ccv 100`. For one with steps, spread
  the steps over 0 to 127: step `k` of `n` steps is `k * 127 / (n - 1)`.
- Drums on `perc`: `bd sn ch oh cy cp lt mt ht`; any other note is a tom of that pitch.

The files share tracker-cycles' limit of 192 new parameter names and 16 files with the other
gear on the card, which is why some parameters have only a CC number.

## The screen

The keys here are those of the Mini. For the Tracker+, see [its keys](#keys-of-the-tracker).

### Mixer

The main screen: a strip for each of the 8 synths, with its engine, patch, level, a meter, the
reverb and delay sends (`R40 D25`) when it has any, and the last note, which lights up while it
plays. A patch in yellow has been changed and not saved.

- A screen button or Left / Right chooses a synth.
- Up / Down and the value buttons change its level.
- The middle button plays the synth's last note, for as long as you hold it. With the value buttons
  meanwhile, it plays again a semitone (`+`, `-`) or an octave (`++`, `--`) higher or lower.
- **Instr + a screen button** opens the screen of that synth.
- **Shift** shows **Save**, **Notes off**, **Save as** and **Load**, for whole setups (see below).
- **FX1** shows the reverb sends of all synths in place of the levels, and **FX2** the delay sends.
  Press it again for the levels, or hold it while you change a value and let go.

The top right corner shows, on both screens:

- **voices**: the total. Keep it to about 10.
- **CPU**: how much of the available time the audio uses.
- **late**: how many times the engines needed more than that. It should stay at 0; if it counts up,
  use fewer voices. Each count is a gap of 3 ms.

The short coloured line at the very top is the worst block of the last moment: yellow, orange, then
red when it comes close to the limit. Red alone isn't a dropout.

Measured on a Mini with the stress test: "late" starts at 14 voices, and 13 with reverb and delay is
the limit.

Loud patches are clipped softly before their level, as in the normal firmware, and a limiter turns
the sum of the synths down when it gets too loud.

### One synth

The waveform of what it plays now, its filter, its sends and level, its envelopes and its LFOs. For
`perc`: the level and the sends of each drum, in place of the filter, envelopes and LFOs. Everything
follows the controls that come in over MIDI.

The arrow keys move a red frame over the screen, and the value buttons change what is in it: `+` and
`-` by one step, `++` and `--` by ten (short lists always by one). **Shift + Up / Down** changes it as well. The frame goes to:

- the waveform: the first five parameters of the engine's oscillators
- the filter: its type, cutoff, resonance and envelope amount
- the reverb send, the delay send and the level
- attack, decay, sustain and release of each envelope
- the wave and the rate of each LFO: the picture and the number (for CHIP's vibrato, the depth and
  the rate)
- for `perc`: the level, reverb send and delay send of each drum
- the row of buttons at the bottom, where Left / Right goes on to the other page

It skips what an engine doesn't have, and stays where it is when you go to another synth that has the
same. A screen button goes straight to its value in the bottom row. All other parameters, such as the
modulation slots, are in the patch editor.

| | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Page 1 | Cutoff | Resonance | Reverb | Delay | Level | Pan | **Load** | **More** |
| Page 2 | Voices | Channel | Engine | Patch | **Edit** | **Save** | **Notes off** | **More** |

- **More** shows the other page.
- **Load** opens the patch browser. It plays the patch under the cursor; Cancel puts the old one
  back.
- **Edit** opens the patch editor of the Community Edition, with all parameters, Save, Save as and
  Init. Its Back button returns here.
- **Engine** shows the list of engines, and loads the one you stop at.
- Voices at 0 turn a synth off.
- **Instr + a screen button** goes to another synth, Instr alone goes back to the mixer.

The filter's curve and the envelopes are drawn from the parameters. They show the shape, not a
measurement.

### Shortcut keys

| Key | What it does |
| --- | --- |
| Fn1 | mixer |
| Fn2 | the screen of the synth that is selected |
| Fn3 | load a patch |
| Fn4 | edit the patch; in the editor, back to the synth |
| Shift + Fn1 | all notes off |
| Shift + Fn2 | save the setup |
| Shift + Fn3 | Master: reverb, delay, limiter and EQ |
| Shift + Fn4 | Config |
| Note | hold, with the value buttons or Up / Down: more or fewer voices for the synth that is selected. With a screen button or Left / Right: selects another synth |
| Delete | hold, with a screen button: mutes that synth, or unmutes it |
| Insert | hold, with a screen button: solos that synth, or not any more. Several can be soloed; a muted one stays silent |
| Instr | with a screen button: opens that synth. Alone, from a synth: the mixer |
| FX1, FX2 | reverb send, delay send: of all synths in the mixer, of the open one on its screen |

Mute and solo aren't saved with the setup. A muted synth goes on playing unheard, so it still takes
CPU time, and it comes back in the middle of its notes.

The Fn keys also work in the patch editor, the patch browser, Config and Master. They no longer
follow the function key settings in Config.

### Keys of the Tracker+

Everything works as on the Mini, with these keys instead:

| Mini | Tracker+ |
| --- | --- |
| Value buttons | jog wheel |
| Centre button | Play |
| Fn1, mixer | Pattern |
| Fn2, the selected synth | Instrument Parameters |
| Fn3, load a patch | Sample Loader |
| Fn4, edit the patch | Sample Editor; Pattern goes back to the mixer |
| Shift + Fn2, save the setup | Shift + File. File alone loads one |
| Shift + Fn3, Shift + Fn4 | Master, Config |
| Shift + Fn1, all notes off | Shift + screen button 2 on the mixer |

The pads play the synth that is selected, in the scale of the open project. In Master, Config and the
patch editor, the buttons of the normal firmware's other screens go to the mixer.

### Setups

A setup is everything at once: for each slot the engine, channel, voices, level, pan, sends and
patch, with the changes to it, and the settings of the reverb, the delay, the limiter and the EQ.
On the mixer, hold **Shift**:

- **Save as** asks for a name.
- **Load** shows the setups. The synths stop, and load again one after the other. Changes that
  weren't saved are lost, without a question.
- **Save** writes to the setup that is open, and asks for a name when there is none yet. It is also
  on page 2 of a synth.

The mixer's title is the name of the setup. A `*` means that a synth has changed since; it doesn't
notice changes in Master. The module starts with the setup that was saved or loaded last.

Changes to a patch stay in the setup, and the patch's own file stays as it was: save it from the
patch editor to use the new sound elsewhere. What MIDI controls moved counts as a change only if the
patch was changed by hand as well: then the setup keeps the patch as it sounds at that moment.

On the SD card, a setup is a folder in `/SynthSetups`, with `setup.txt` and the changed patches by
slot number. Copy, rename or delete the whole folder. `/SynthModule.txt` names the last one, and has
a copy of its settings for when the folder is gone.

### Menu

The Menu button also reaches Config, and **Master**, with the settings of the reverb, the delay, the
limiter and the EQ. They are part of the setup, and also of the open project, as in the normal firmware: opening
a project replaces them until a setup is loaded.

## MIDI

The MIDI input and USB MIDI work at the same time.

**The MIDI output is a thru:** it repeats everything that comes in at the MIDI In jack, on all channels, also the clock
and SysEx. So you can chain another synth behind the module; give it a channel that no engine here
uses. What comes in over USB isn't passed on. **Config > MIDI > MIDI out** turns it off, and is
kept when you switch the module off.

| Message | Effect |
| --- | --- |
| Notes | velocity sensitive |
| Program change | patch, counting from 0 as on the screen |
| Pitch bend, channel pressure | passed to the engine |
| CC 7, CC 10 | level, pan (64 is the middle) |
| CC 8, CC 9 | reverb send, delay send (`room` and `delay` in the tracker-cycles files) |
| CC 102 to 107 | the patch's macros |
| CC 120, CC 123, Stop | all notes off |
| Clock | tempo of the synced LFOs |

## How it keeps up

Measured on a Mini with the load tests (branch `minisynths/synth-load-test`), a 2.9 ms audio block:
eight engines take 1.5 ms on average this way, against 2.0 ms the stock way, and no block took
longer than 2.6 ms with up to 14 voices.

- The voices are in the fast internal RAM (`SynthModuleHeap`).
- Each engine renders two blocks at a time, half of the engines in each block.
- At most two engines start notes in a block, drums first.

The price is up to 6 ms of extra delay on a note, and up to about 6 ms more for some engines when many
start on the same step.

## Emulator test

`util/synth_module_emu/run.sh` plays the same module code and engines in QEMU, and checks channels,
note offs, program changes, controls, a random stress run, the settings, the sends, and what the
patch editor and the screen ask of it. It does not run the buttons, the patch editor itself, the
MIDI ports or the SD card, and its timing is not that of a Mini.

`util/synth_module_emu/screens/run.sh` then draws the screens as pictures from what it found, with
the drawing code and the fonts of the Mini.

## All controls

CC numbers of the parameters, with the name in the tracker-cycles files.

### How the numbers are given

The module gives a new engine its numbers by itself:

1. A parameter keeps the CC number that its engine gives it. If two have the same one, the first gets it.
2. The others get 84 to 101 and then 108 to 119, in the engine's order, skipping numbers that are
   taken. That is at most 30, and any parameter after that has no CC.
3. An engine with drums, like PERC, gets 12 to 101 in order instead.

An update of an engine that adds or moves parameters can change the numbers of rules 2 and 3.
CC 7 to 10 and 102 to 107 always do what [MIDI](#midi) says, whatever an engine gives them.
The screen doesn't show the numbers.

### Parameters without a CC

These are set in the patch editor:

| Engine | Parameters |
| --- | --- |
| `phz` | Src 6, Dest 6, Amt 6, Character 1, Character 2, Model |
| `vap` | Dest 5, Amt 5, Src 6, Dest 6, Amt 6 |
| `wtfm` | Amt 5, Src 6, Dest 6, Amt 6, Reset 1, Reset 2 |

Voice Sleep, which all the engines here but PERC have, has no CC either.

### acd

| CC | Name | Parameter | Values |
| --- | --- | --- | --- |
| 20 | `osc1lvl` | Saw Mix (oscillators) | 0 to 1 |
| 21 | `osc2lvl` | Square Mix (oscillators) | 0 to 1 |
| 22 | `sublevel` | Sub Mix (oscillators) | 0 to 1 |
| 23 | `noise` | Noise (oscillators) | -1 to 1 |
| 24 | `pw` | PW (oscillators) | 0 to 1 |
| 84 | `osctype` | Sub Mode (oscillators) | 0 -1 Oct Square, 1 -1 Oct Pulse, 2 -1 Oct Triangle, 3 -2 Oct Square, 4 -2 Oct Pulse, 5 -2 Oct Triangle |
| 25 | `lfopwm1` | PW LFO (oscillators) | -1 to 1 |
| 26 | `envpwm1` | PW Env (oscillators) | -1 to 1 |
| 27 | `lfopitch` | Pitch LFO (oscillators) | -3 to 3 |
| 74 | `cutoff` | Cutoff (filter) | 20 to 20000 |
| 71 | `resonance` | Resonance (filter) | 0 to 1.5 |
| 85 | `ftype` | Type (filter) | 0 LP SV12, 1 LP SV24, 2 LP RD3 |
| 86 | `tracking` | Note Track (filter) | -2 to 2 |
| 78 | `lfocutoff` | Filter LFO (filter) | -1 to 1 |
| 77 | `fegdepth` | Env Amount (filter) | -1 to 1 |
| 80 | `fattack` | Attack (filter envelope) | 0 to 10 |
| 81 | `fdecay` | Decay (filter envelope) | 0 to 10 |
| 82 | `fsustain` | Sustain (filter envelope) | 0 to 1 |
| 83 | `frelease` | Release (filter envelope) | 0 to 10 |
| 75 | `attack` | Attack (amplifier envelope) | 0 to 10 |
| 72 | `ampdecay` | Decay (amplifier envelope) | 0 to 10 |
| 76 | `ampsustain` | Sustain (amplifier envelope) | 0 to 1 |
| 73 | `release` | Release (amplifier envelope) | 0 to 10 |
| 54 | `lforate` | Frequency (lfo) | 0.099 to 100 |
| 87 | `lfowave` | Waveform (lfo) | 0 Triangle, 1 Sin, 2 Ramp Up, 3 Ramp Down, 4 Square, 5 Rnd S&H |
| 88 | `lfokeysync` | Retrigger (lfo) | 0 Note, 1 One Shot, 2 Free Running |
| 89 | `legatomode` | Glide Mode (glide) | 0 Always, 1 Overlap, 2 Legato, 3 Legato O. |
| 90 | `glide` | Glide Time (glide) | 0 to 3 |
| 91 |  | Volume | 0 to 2 |

### chip

| CC | Name | Parameter | Values |
| --- | --- | --- | --- |
| 20 | `model` | Model (oscillator) | 0 2A03 Pulse, 1 SID Saw/Tri, 2 Noise / LFSR, 3 FM Bell, 4 Super Square, 5 Zap / Laser, 6 Arp Chord, 7 Chip Drum |
| 21 | `coarse1` | Tune (oscillator) | -24 to 24 |
| 22 | `fine1` | Fine (oscillator) | -100 to 100 |
| 23 | `pw` | Duty / Shape (oscillator) | 0 to 1 |
| 24 | `lfo2rate` | PWM Rate (oscillator) | 0.099 to 40 |
| 25 | `lfopwm1` | PWM Depth (oscillator) | 0 to 1 |
| 26 | `sublevel` | Sub Osc (oscillator) | 0 to 1 |
| 27 | `chord` | Chord Arp (chords, sweep, vibrato) | 0 Off, 1 Octave, 2 Fifth, 3 Major, 4 Minor, 5 Sus4, 6 Maj7, 7 Min7 |
| 28 | `arpspeed` | Arp Speed (chords, sweep, vibrato) | 5 to 75 |
| 29 | `sweepdepth` | Pitch Sweep (chords, sweep, vibrato) | -36 to 36 |
| 30 | `sweeprate` | Sweep Time (chords, sweep, vibrato) | 0.02 to 2 |
| 54 | `lforate` | Vibrato Rate (chords, sweep, vibrato) | 0.5 to 25 |
| 31 | `lfopitch` | Vibrato Depth (chords, sweep, vibrato) | 0 to 1 |
| 75 | `attack` | Attack (amplifier envelope) | 0 to 5 |
| 72 | `ampdecay` | Decay (amplifier envelope) | 0.01 to 5 |
| 76 | `ampsustain` | Sustain (amplifier envelope) | 0 to 1 |
| 73 | `release` | Release (amplifier envelope) | 0.01 to 5 |
| 74 | `cutoff` | Cutoff (filter and crush) | 80 to 18000 |
| 71 | `resonance` | Resonance (filter and crush) | 0 to 1 |
| 77 | `fegdepth` | Env Amt (filter and crush) | -1 to 1 |
| 84 | `bitcrush` | Bitcrush (filter and crush) | 2 to 16 |
| 85 | `decimate` | Decimate (filter and crush) | 1 to 32 |
| 86 | `legatomode` | Glide Mode (glide) | 0 Always, 1 Overlap, 2 Legato |
| 87 | `glide` | Glide Time (glide) | 0 to 2 |
| 88 |  | Volume | 0 to 2 |

### dirt

| CC | Name | Parameter | Values |
| --- | --- | --- | --- |
| 20 | `wave` | Shape (oscillators) | 0 to 1 |
| 22 | `sublevel` | Sub Mix (oscillators) | 0 to 1 |
| 23 | `noise` | Noise Mix (oscillators) | -1 to 1 |
| 24 | `warp` | Warp (oscillators) | -1 to 1 |
| 84 | `osctype` | Sub Mode (oscillators) | 0 -1 Oct Square, 1 -1 Oct Pulse, 2 -1 Oct Triangle, 3 -2 Oct Square, 4 -2 Oct Pulse, 5 -2 Oct Triangle |
| 25 | `lfodepth` | Warp LFO (oscillators) | -1 to 1 |
| 26 | `moddepth` | Warp Env (oscillators) | -1 to 1 |
| 85 | `lfopitch` | Pitch LFO (oscillators) | -3 to 3 |
| 86 | `disttype` | Shaper (distortion) | 0 None, 1 Saturate, 2 Overdrive, 3 Diode, 4 Fuzz, 5 Asymmetric, 6 Sin, 7 Sin+, 8 Rectifier, 9 Bitcrush, 10 Bitcrush+, 11 Redux, 12 Redux+, 13 Bit+Redux |
| 27 | `drive` | Amount (distortion) | 0 to 1 |
| 87 |  | Routing | 0 Pre Filter, 1 Post Filter |
| 28 | `envdist` | Mod Env (distortion) | -1 to 1 |
| 88 | `distort` | Pre Gain (distortion) | 0 to 1 |
| 74 | `cutoff` | Cutoff (filter) | 20 to 20000 |
| 71 | `resonance` | Resonance (filter) | 0 to 1.5 |
| 89 | `ftype` | Type (filter) | 0 LP SV12, 1 LP SV24, 2 LP RD3 |
| 90 | `tracking` | Note Track (filter) | -2 to 2 |
| 78 | `lfocutoff` | Filter LFO (filter) | -1 to 1 |
| 77 | `fegdepth` | Env Amount (filter) | -1 to 1 |
| 80 | `fattack` | Attack (filter envelope) | 0 to 10 |
| 81 | `fdecay` | Decay (filter envelope) | 0 to 10 |
| 82 | `fsustain` | Sustain (filter envelope) | 0 to 1 |
| 83 | `frelease` | Release (filter envelope) | 0 to 10 |
| 75 | `attack` | Attack (amplifier envelope) | 0 to 10 |
| 72 | `ampdecay` | Decay (amplifier envelope) | 0 to 10 |
| 76 | `ampsustain` | Sustain (amplifier envelope) | 0 to 1 |
| 73 | `release` | Release (amplifier envelope) | 0 to 10 |
| 54 | `lforate` | Frequency (lfo) | 0.099 to 100 |
| 91 | `lfowave` | Waveform (lfo) | 0 Triangle, 1 Sin, 2 Ramp Up, 3 Ramp Down, 4 Square, 5 Rnd S&H |
| 92 | `lfokeysync` | Retrigger (lfo) | 0 Note, 1 One Shot, 2 Free Running |
| 93 | `legatomode` | Glide Mode (glide) | 0 Always, 1 Overlap, 2 Legato, 3 Legato O. |
| 94 | `glide` | Glide Time (glide) | 0 to 3 |
| 95 |  | Volume | 0 to 2 |

### fat

| CC | Name | Parameter | Values |
| --- | --- | --- | --- |
| 22 | `fatness` | Fatness (oscillators) | 0 to 1 |
| 23 | `bright` | Brightness (oscillators) | -1 to 1 |
| 24 | `lfodepth` | FatnessLFO (oscillators) | 0 to 1 |
| 20 | `timbre` | Timbre (oscillators) | 0 to 1 |
| 21 | `noise` | Noise (oscillators) | 0 to 1 |
| 84 | `oscsync` | Reset (oscillators) | 0 Off, 1 On |
| 85 | `ftype` | Type (filter) | 0 LP MG24, 1 LP OB24, 2 LP OB12 |
| 74 | `cutoff` | Cutoff (filter) | 20 to 20000 |
| 71 | `resonance` | Resonance (filter) | 0 to 1.5 |
| 78 | `lfocutoff` | Filter LFO (filter) | -1 to 1 |
| 77 | `fegdepth` | Env Amount (filter) | -1 to 1 |
| 80 | `fattack` | Attack (filter envelope) | 0 to 10 |
| 81 | `fdecay` | Decay (filter envelope) | 0 to 10 |
| 82 | `fsustain` | Sustain (filter envelope) | 0 to 1 |
| 83 | `frelease` | Release (filter envelope) | 0 to 10 |
| 75 | `attack` | Attack (amplifier envelope) | 0 to 10 |
| 72 | `ampdecay` | Decay (amplifier envelope) | 0 to 10 |
| 76 | `ampsustain` | Sustain (amplifier envelope) | 0 to 1 |
| 73 | `release` | Release (amplifier envelope) | 0 to 10 |
| 54 | `lforate` | Frequency (lfo) | 0.099 to 100 |
| 86 | `lfowave` | Waveform (lfo) | 0 Triangle, 1 Sin, 2 Ramp Up, 3 Ramp Down, 4 Square, 5 Rnd S&H |
| 87 | `lfokeysync` | Retrigger (lfo) | 0 Note, 1 One Shot, 2 Free Running |
| 88 | `legatomode` | Glide Mode (glide) | 0 Always, 1 Overlap, 2 Legato, 3 Legato O. |
| 89 | `glide` | Glide Time (glide) | 0 to 3 |
| 90 |  | Volume | 0 to 2 |

### oxide

No tracker-cycles file, so its parameters have only numbers.

| CC | Name | Parameter | Values |
| --- | --- | --- | --- |
| 20 |  | Sample Tune | -24 to 24 |
| 21 |  | Start Offset | 0 to 0.95 |
| 22 |  | Wow Depth | 0 to 1 |
| 23 |  | Flutter Rate | 2 to 28 |
| 24 |  | Sub / Ring | -1 to 1 |
| 25 |  | Pre-Noise | 0 to 1 |
| 26 |  | Tape Bias (Slew) | 0 to 1 |
| 27 |  | Preamp Gain | 0 to 24 |
| 84 |  | Vel -> Drive | 0 to 1 |
| 28 |  | Tape Dust | 0 to 1 |
| 29 |  | Bit / SR Crush | 0 to 1 |
| 54 |  | Drift LFO | 0 to 1 |
| 74 |  | Cutoff | 40 to 16000 |
| 71 |  | Resonance | 0 to 1 |
| 30 |  | Rail Sag | 0 to 1 |
| 77 |  | Filter Env Amt | -1 to 1 |
| 70 |  | LP / BP Morph | 0 to 1 |
| 31 |  | Key Track | 0 to 1 |
| 75 |  | Amp Attack | 0.002 to 6 |
| 72 |  | Amp Decay | 0.005 to 6 |
| 76 |  | Amp Sustain | 0 to 1 |
| 73 |  | Amp Release | 0.01 to 8 |
| 80 |  | Filter Attack | 0.002 to 5 |
| 81 |  | Filter Decay | 0.005 to 6 |
| 82 |  | Filter Sustain | 0 to 1 |
| 83 |  | Filter Release | 0.01 to 8 |
| 85 |  | Glide Mode | 0 Always, 1 Overlap, 2 Legato |
| 86 |  | Glide Time | 0 to 2 |
| 87 |  | Volume | 0 to 2 |

### perc

| CC | Name | Parameter | Values |
| --- | --- | --- | --- |
| 12 |  | Kick Body Wave | 0 to 175 in whole steps |
| 13 | `bdtune` | Kick Pitch | 12 to 119 |
| 14 |  | Kick Body Attack | 0 to 100 |
| 15 | `bddecay` | Kick Body Decay | 0 to 10 |
| 16 | `bdtone` | Kick Transient Timbre | -1 to 1 |
| 17 | `bdclick` | Kick Transient Level | 0 to 1 |
| 18 |  | Kick Mod Decay | 0 to 10 |
| 19 | `bdmod` | Kick Mod Amount | -1 to 1 |
| 20 | `bdmodel` | Kick Model | 0 Classic8, 1 Synced8, 2 Classic9 |
| 21 |  | Tom Body Wave | 0 to 175 in whole steps |
| 22 |  | Tom Body Attack | 0 to 100 |
| 23 | `tomdecay` | Tom Body Decay | 0 to 10 |
| 24 |  | Tom Transient Timbre | 0 to 1 |
| 25 |  | Tom Transient Level | 0 to 2 |
| 26 |  | Tom Mod Decay | 0 to 10 |
| 27 |  | Tom Pitch Mod | -10 to 10 |
| 28 |  | Tom Wave Mod | -1 to 1 |
| 29 |  | Tom Model | 0 Classic, 1 Classic+, 2 Resonant |
| 30 |  | Snare Body Wave | 0 to 175 in whole steps |
| 31 | `sntune` | Snare Pitch | 12 to 119 |
| 32 | `sntone` | Snare Tone | 0 to 1 |
| 33 | `snmodel` | Snare Model | 0 Classic8, 1 Classic9, 2 Classic9+, 3 Modern, 4 Modern+ |
| 34 | `sndecay` | Snare Body Decay | 0 to 10 |
| 35 |  | Snare Snap Attack | 0 to 100 |
| 36 |  | Snare Snap Decay | 0 to 10 |
| 37 | `snnoise` | Snare Body/Snap Mix | -1 to 1 |
| 38 |  | Snare Snap Timbre | 0 to 1 |
| 39 |  | Snare Decay Shape | 0 to 1 |
| 40 | `chdecay` | Hihat Closed Decay | 0 to 10 |
| 41 | `ohdecay` | Hihat Open Decay | 0 to 10 |
| 42 |  | Hihat HPF Cutoff | 10 to 20000 |
| 43 | `hhtone` | Hihat LPF Cutoff | 10 to 20000 |
| 44 |  | Hihat Tone Pitch | 100 to 880 |
| 45 |  | Hihat Tone/Noise Mix | -1 to 1 |
| 46 |  | Hihat Timbre | 0 to 24 |
| 47 | `hhmodel` | Hihat Model | 0 Classic, 1 FM |
| 48 | `cytone` | Cymbal Body Filter | 500 to 10000 |
| 49 |  | Cymbal Impact Filter | 500 to 10000 |
| 50 | `cydecay` | Cymbal Body Decay | 0 to 10 |
| 51 |  | Cymbal Impact Decay | 0 to 10 |
| 52 | `cytune` | Cymbal Tone Pitch | 80 to 880 |
| 53 |  | Cymbal Tone/Noise Mix | -1 to 1 |
| 54 |  | Cymbal Impact/Body Mix | -1 to 1 |
| 55 |  | Cymbal Model | 0 Classic, 1 FM |
| 56 |  | Cymbal Timbre | 0 to 24 |
| 57 | `cpmodel` | Perc Model | 0 Clap, 1 Clap+, 2 Maracas, 3 Shaker, 4 Cowbell |
| 58 |  | Perc Variation | 0 to 1 |
| 59 | `cpfilter` | Perc Timbre | 0 to 1 |
| 60 | `cpdecay` | Perc Decay | 0 to 2 |
| 61 | `bdlevel` | Kick Level | 0 to 2 |
| 62 |  | Kick Panning | -1 to 1 |
| 63 |  | Kick Delay | 0 to 1 |
| 64 |  | Kick Reverb | 0 to 1 |
| 65 |  | Kick Output | 0 Main, 1 Post Overdrive, 2 Post EQ |
| 66 | `tomlevel` | Tom Level | 0 to 2 |
| 67 |  | Tom Panning | -1 to 1 |
| 68 |  | Tom Delay | 0 to 1 |
| 69 |  | Tom Reverb | 0 to 1 |
| 70 |  | Tom Output | 0 Main, 1 Post Overdrive, 2 Post EQ |
| 71 | `snlevel` | Snare Level | 0 to 2 |
| 72 |  | Snare Panning | -1 to 1 |
| 73 |  | Snare Delay | 0 to 1 |
| 74 |  | Snare Reverb | 0 to 1 |
| 75 |  | Snare Output | 0 Main, 1 Post Overdrive, 2 Post EQ |
| 76 | `hhlevel` | Hihat Level | 0 to 2 |
| 77 |  | Hihat Panning | -1 to 1 |
| 78 |  | Hihat Delay | 0 to 1 |
| 79 |  | Hihat Reverb | 0 to 1 |
| 80 |  | Hihat Output | 0 Main, 1 Post Overdrive, 2 Post EQ |
| 81 | `cylevel` | Cymbal Level | 0 to 2 |
| 82 |  | Cymbal Panning | -1 to 1 |
| 83 |  | Cymbal Delay | 0 to 1 |
| 84 |  | Cymbal Reverb | 0 to 1 |
| 85 |  | Cymbal Output | 0 Main, 1 Post Overdrive, 2 Post EQ |
| 86 | `cplevel` | Perc Level | 0 to 2 |
| 87 |  | Perc Panning | -1 to 1 |
| 88 |  | Perc Delay | 0 to 1 |
| 89 |  | Perc Reverb | 0 to 1 |
| 90 |  | Perc Output | 0 Main, 1 Post Overdrive, 2 Post EQ |
| 91 | `drive` | Waveshaper Level | 0 to 1 |
| 92 | `disttype` | Waveshaper Type | 0 Saturate, 1 Overdrive, 2 Overdrive+, 3 Bitcrush, 4 Bitcrush+ |
| 93 | `eqlow` | EQ Low 80 Hz | -18 to 18 |
| 94 |  | EQ Mid 2.5 kHz | -18 to 18 |
| 95 | `eqhigh` | EQ High 12 kHz | -18 to 18 |

### phz

| CC | Name | Parameter | Values |
| --- | --- | --- | --- |
| 22 | `wave1` | Shape 1 (oscillators) | 0 to 1 |
| 27 | `wave2` | Shape 2 (oscillators) | 0 to 1 |
| 21 | `xmod1` | Osc1 XMod (oscillators) | 0 to 1 |
| 23 | `ymod1` | Osc1 YMod (oscillators) | 0 to 1 |
| 28 | `xmod2` | Osc2 XMod (oscillators) | 0 to 1 |
| 29 | `ymod2` | Osc2 YMod (oscillators) | 0 to 1 |
| 20 | `oscmix` | Mix (oscillators) | -1 to 1 |
| 25 | `coarse1` | Tune 1 (oscillators) | -36 to 36 in whole steps |
| 30 | `coarse2` | Tune 2 (oscillators) | -36 to 36 |
| 24 | `detune` | Detune (oscillators) | 0 to 100 in whole steps |
| 26 | `fine1` | Finetune (oscillators) | -100 to 100 |
| 84 |  | Reset 1 | 0 Off, 1 On |
| 85 |  | Reset 2 | 0 Off, 1 On |
| 86 | `ftype` | Type (filter) | 0 LP MG24, 1 LP OB24, 2 LP OB12, 3 LP SV24, 4 LP SV12, 5 HP OB24, 6 HP OB12, 7 HP SV24, 8 HP SV12, 9 BP OB24, 10 BP OB12, 11 BP SV24, 12 BP SV12, 13 Notch SV24, 14 Notch SV12 |
| 74 | `cutoff` | Cutoff (filter) | 20 to 20000 |
| 71 | `resonance` | Resonance (filter) | 0 to 1.5 |
| 77 | `fegdepth` | Env Amount (filter) | -1 to 1 |
| 46 | `mattack` | Attack (modulation envelope) | 0 to 10 |
| 47 | `egdecay` | Decay (modulation envelope) | 0 to 10 |
| 48 | `egsustain` | Sustain (modulation envelope) | 0 to 1 |
| 49 |  | Release (modulation envelope) | 0 to 10 |
| 75 | `attack` | Attack (amplifier envelope) | 0 to 10 |
| 72 | `ampdecay` | Decay (amplifier envelope) | 0 to 10 |
| 76 | `ampsustain` | Sustain (amplifier envelope) | 0 to 1 |
| 73 | `release` | Release (amplifier envelope) | 0 to 10 |
| 80 | `fattack` | Attack (filter envelope) | 0 to 10 |
| 81 | `fdecay` | Decay (filter envelope) | 0 to 10 |
| 82 | `fsustain` | Sustain (filter envelope) | 0 to 1 |
| 83 | `frelease` | Release (filter envelope) | 0 to 10 |
| 87 | `lforate` | Frequency (lfos) | 0 to 100 |
| 88 | `lfowave` | Waveform (lfos) | 0 Triangle, 1 Sin, 2 Ramp Up, 3 Ramp Down, 4 Square, 5 Rnd S&H |
| 89 | `lfokeysync` | Retrigger (lfos) | 0 Note, 1 One Shot, 2 Free Running |
| 90 | `lfo1sync` | Sync (lfos) | 0 Off, 1 On |
| 91 | `lfo2rate` | Frequency (lfos) | 0 to 100 |
| 92 | `lfo2wave` | Waveform (lfos) | 0 Triangle, 1 Sin, 2 Ramp Up, 3 Ramp Down, 4 Square, 5 Rnd S&H |
| 93 |  | Retrigger (LFO 2) | 0 Note, 1 One Shot, 2 Free Running |
| 94 | `lfo2sync` | Sync (lfos) | 0 Off, 1 On |
| 95 | `legatomode` | Glide Mode (glide) | 0 Always, 1 Overlap, 2 Legato, 3 Legato O. |
| 96 | `glide` | Glide Time (glide) | 0 to 3 |
| 97 | `tracking` | Note Track (filter) | -2 to 2 |
| 98 |  | Volume | 0 to 2 |
| 99 |  | Src 1 | 0 Env Amp, 1 Env Filter, 2 Env Aux, 3 LFO 1, 4 LFO 2 |
| 100 |  | Dest 1 | 0 Osc1 Pitch, 1 Osc2 Pitch, 2 Osc1 XMod, 3 Osc1 YMod, 4 Osc2 XMod, 5 Osc2 YMod, 6 Osc Mix, 7 Filter Cutoff, 8 Env Amp S, 9 Env Filter S, 10 Env Aux S, 11 Env Filter D, 12 Osc1 Shape, 13 Osc2 Shape, 14 Volume |
| 101 |  | Amt 1 | -4 to 4 |
| 108 |  | Src 2 | 0 Env Amp, 1 Env Filter, 2 Env Aux, 3 LFO 1, 4 LFO 2 |
| 109 |  | Dest 2 | 0 Osc1 Pitch, 1 Osc2 Pitch, 2 Osc1 XMod, 3 Osc1 YMod, 4 Osc2 XMod, 5 Osc2 YMod, 6 Osc Mix, 7 Filter Cutoff, 8 Env Amp S, 9 Env Filter S, 10 Env Aux S, 11 Env Filter D, 12 Osc1 Shape, 13 Osc2 Shape, 14 Volume |
| 110 |  | Amt 2 | -4 to 4 |
| 111 |  | Src 3 | 0 Env Amp, 1 Env Filter, 2 Env Aux, 3 LFO 1, 4 LFO 2 |
| 112 |  | Dest 3 | 0 Osc1 Pitch, 1 Osc2 Pitch, 2 Osc1 XMod, 3 Osc1 YMod, 4 Osc2 XMod, 5 Osc2 YMod, 6 Osc Mix, 7 Filter Cutoff, 8 Env Amp S, 9 Env Filter S, 10 Env Aux S, 11 Env Filter D, 12 Osc1 Shape, 13 Osc2 Shape, 14 Volume |
| 113 |  | Amt 3 | -4 to 4 |
| 114 |  | Src 4 | 0 Env Amp, 1 Env Filter, 2 Env Aux, 3 LFO 1, 4 LFO 2 |
| 115 |  | Dest 4 | 0 Osc1 Pitch, 1 Osc2 Pitch, 2 Osc1 XMod, 3 Osc1 YMod, 4 Osc2 XMod, 5 Osc2 YMod, 6 Osc Mix, 7 Filter Cutoff, 8 Env Amp S, 9 Env Filter S, 10 Env Aux S, 11 Env Filter D, 12 Osc1 Shape, 13 Osc2 Shape, 14 Volume |
| 116 |  | Amt 4 | -4 to 4 |
| 117 |  | Src 5 | 0 Env Amp, 1 Env Filter, 2 Env Aux, 3 LFO 1, 4 LFO 2 |
| 118 |  | Dest 5 | 0 Osc1 Pitch, 1 Osc2 Pitch, 2 Osc1 XMod, 3 Osc1 YMod, 4 Osc2 XMod, 5 Osc2 YMod, 6 Osc Mix, 7 Filter Cutoff, 8 Env Amp S, 9 Env Filter S, 10 Env Aux S, 11 Env Filter D, 12 Osc1 Shape, 13 Osc2 Shape, 14 Volume |
| 119 |  | Amt 5 | -4 to 4 |

### drms

DRMS is a drum kit plugin that isn't included: copy its `.psyn` file to `System/Synths` and choose it
under More > Engine. Its parameters have no CC numbers.

- **Its screen**: below are the nine drums, each with its sound and bars for tuning, decay and level (T, D, L),
  and on the right what they share. The arrow keys move over them and the value buttons change them.
- **The panels at the top** show the drum the cursor was on last: three values that depend on its sound, Thud, Attack,
  Filter, Pitch Env, Pitch Decay and Pan. The Cutoff button changes that drum's Filter. The scope shows all that plays.
- **Notes**: C-5, D-5, E-5, F-5, G-5, A-5, B-5 and C-6 play drums 1 to 8. The ninth is pitched and plays the notes below
  and above them. The button for the test note plays the chosen drum.
- The rest, such as chokes, velocity and pads, is in the patch editor.

### cpiano

The piano of SuperDirt's `superpiano`, which is mda Piano by Paul Kellett. With the patch SuperPiano it sounds
the same as in SuperCollider. Its samples are in the plugin. Like CP303 it isn't in the first setup: give it to a
synth under More > Engine, and set the channel to 10, which is the one in its tracker-cycles file. It also runs in
the normal Community Edition firmware (Mini, Tracker+).

- **For lines from SuperDirt**: `muffle`, `stereo` and `detune` have superpiano's values. A velocity of 100 is
  its `velocity 1`. There, softer notes also use a softer hammer; `hard` does that here.
- **Decay**: superpiano ties it to the length of a note, 0.1 for one second. Here it is a setting. SuperPiano
  has 0.1, and SuperPiano Ring lets notes ring for longer.
- **Release**: how long a string sounds after its key. The highest keys have no dampers, as on a piano.
- **Pedal**: while it is on, notes ring on after their end. It is macro 6 (FX `f` in a pattern, on from 64),
  and CC 64.
- **Hardness** picks the sample of a lower key, which is brighter, or of a higher one. **Vel Hardness** does so
  for hard notes only, and **Dynamics** is how much quieter soft notes are.
- **Tone**, **Width** and **Decay** also change notes that sound already. The others count from the next note.
- **Its screen**: how three keys fade and stop; loudness and hammer from soft to hard; how loud the keys are left
  and right; and how far each key is off.
- Other patches: mda Piano's own eight programs, and Soft Felt.

| CC | Name | Parameter | Values |
| --- | --- | --- | --- |
| 24 |  | Tune | -24 to 24 |
| 84 |  | Volume | 0 to 2 |
| 21 | `hard` | Hardness (hammer) | 0 to 1 |
| 22 | `velhard` | Vel Hardness (hammer) | 0 to 1 |
| 20 | `velcurve` | Dynamics (hammer) | 0 to 1 |
| 74 | `muffle` | Tone | 0 to 1 (`muffle`: 0 to 1.25) |
| 77 | `velmuff` | Vel Tone | 0 to 1 |
| 72 | `dec` | Decay (strings) | 0 to 1 |
| 73 | `rel` | Release (strings) | 0 to 1 |
| 64 | `pedal` | Pedal (strings) | 0 Off, 1 On |
| 23 | `stereo` | Width | 0 to 1 |
| 25 |  | Fine (tuning) | -0.5 to 0.5 semitones |
| 26 | `randtune` | Random (tuning) | 0 to 1 |
| 27 | `detune` | Stretch (tuning) | 0 to 1 (0.5 is none) |

### cx7

FM with six operators, as in Yamaha's DX7, whose voices it plays. Its sound was compared with that of Dexed, a DX7
for computers: with 604 voices of random settings the difference is about as small as rounding makes it. Give it to a
synth under More > Engine, and set the channel to 9, which is the one in its tracker-cycles file (and CHIP's in the
first setup).

- **A DX7's banks**: open `synth-plugin-sdk/tools/cx7_banks.html` in a browser, on a computer. Drop `.syx` files of 32
  voices on it, and unpack the zip that you get into `System/Synths/Patches/CX7` on the SD card. The page works without
  the internet and sends nothing. Patches in a folder of their own are found with the patch browser. Only those
  directly in `CX7` have a program number.
- **Values** are the DX7's own, 0 to 99 for most. The patch editor has all of them.
- **FM** makes all modulation stronger or weaker, so it is the brightness. **Attack**, **Decay** and **Release** are
  added to all envelopes: 0 is as in the patch, and more is longer.
- **Macros**: FM, Feedback, Attack, Decay, Algorithm and Vibrato. In the first five 64 changes nothing.
- **Algorithm "Free"**, after the 32nd: every operator can modulate every other one and itself, and go to the output,
  each by an amount of its own. That is how SuperDirt's `superfm` works. The amounts are in radians, 0 to 10, under
  FM 1-3, FM 4-6 and FM Out in the patch editor. The page above also makes a patch of `superfm` settings. That is
  close, not the same: its envelopes have other shapes. Free takes about twice as much of the processor.
- **Voices**: up to 8. Six operators are not cheap, so watch `late` at the top right.
- **Its screen**: how the operators are connected, with those that you hear at the bottom; the envelope of each for a
  note of two seconds, with its ratio; and the LFO. For Free, a column is where an operator goes: how much to each of
  the six, and to the output.
- Every setting also changes the notes that sound already.

| CC | Name | Parameter | Values |
| --- | --- | --- | --- |
| 14 to 19 | `amp1` to `amp6` | Level of each operator | 0 to 99 |
| 20 to 25 | `ratio1` to `ratio6` | Coarse | 0 to 31, 0 is 0.5 |
| 26 to 31 | `fine1` to `fine6` | Fine | 0 to 99 hundredths more |
| 46 to 51 | `detune1` to `detune6` | Detune | -7 to 7 |
| 70 | `alg` | Algorithm | 1 to 32, 33 is Free |
| 71 | `feedback` | Feedback | 0 to 7 |
| 74 | `fmamt` | FM | 0 to 2 |
| 75, 72, 73 | `attack`, `decay`, `release` | Attack, Decay, Release | -50 to 50 |
| 76 | `transpose` | Transpose | -24 to 24 |
| 54 | `lfospeed` | LFO Speed | 0 to 99 |
| 55 | `lfowave` | LFO Wave | 0 Triangle, 1 Saw Down, 2 Saw Up, 3 Square, 4 Sine, 5 Random |
| 77 | `lfodelay` | LFO Delay | 0 to 99 |
| 78, 79 | `lfopitch`, `lfoamp` | LFO Pitch, LFO Amp | 0 to 99 |
| 80 | `pmsens` | Pitch Sens | 0 to 7 |
| 84 | | Volume | 0 to 2 |

The module also gives the free numbers, 85 to 101 and 108 to 119, to envelope settings of operators 6 and 5.

### cp303

A 303 with one voice, made to sound like the SuperCollider synth `tb303` it is named after. It isn't in
the first setup: give it to a synth under More > Engine, and set the channel to 8, which is the one in
its tracker-cycles file. It also runs in the normal Community Edition firmware.

- **Slide**: play the next note before the last one ends (`slid`).
- **Accent**: a velocity of Accent From or more (`acc`). It starts at 101, so that notes without
  an accent, which are often 100, stay normal. 128 turns accents off.
- **Accent Build**: accents in a row get stronger, as on the hardware.
- **Type**: 0 is a transistor ladder, 1 a diode ladder. Diode Drive and Diode Res Limit only do something on 1.
- **By step, on the Tracker itself**: in a pattern of the normal Community Edition firmware (Mini, Tracker+),
  FX `a` to `f` are the patch's macros: `a` Cutoff, `b` Resonance, `c` Env Mod, `d` Slide, `e` Accent and
  `f` Octave. Accent is on from 64. Octave snaps to the nearest of
  0 (-2), 32 (-1), 64 (none), 96 (+1) and 127 (+2). That is with the macro's Amount at 1. The macros can
  be given other parameters in the patch editor.
  A value stays until the next one in that column, so put a 0 (Octave: 64) on the step after it.
  The Slide effect has four ranges: 0 to 31 is a normal note, 32 to 63 **tie**, 64 to 95 slide, 96 to 127 slide
  and tie. A tied note goes on past Gate Len, until the next note or a note off. With Gate Len at Full there is
  nothing to tie. If the patch has Step Slide on, every note slides and none is tied.
  Slide goes on the note that is slid *to*; `slid` in tracker-cycles goes on the note before it.
- **By step, over MIDI to Tracker Synths**: CC 105 to 107, or 88 to 90, are Slide, Accent and Octave with the same
  values. Each only counts for the note it comes with, just before or after it. The next note without it goes back to
  what the patch has. Nothing changes until that note, so one that still sounds keeps its accent and octave.
  Cutoff, Resonance and Env Mod stay until they are changed. To keep slide on, turn on Step Slide in the patch.
- **Its screen**: a filter sweep with and without an accent, three accents in a row, the slide, what the drive does
  to a sine, and the unit. The arrow keys and the value buttons change the values below them.
- **Slides from tracker-cycles** need the note to last its whole step. Up to version 1.2 a `legato` below 1
  ends it before the next one, also with `slid`: leave `legato` out, or make it 1 on those steps.
- **Held notes die away**, as on a TB-303: a fixed 3 to 4 seconds, whatever Decay is, which is for the filter only.
  A slide goes on with the volume of the note before it. At its end a note goes on for 8 ms and fades in 8 more.
- **Gate Len**: ends notes after 5 to 100 % of a step (a sixteenth), also when their key is held for longer. It never
  makes one longer. Full, as it starts, leaves them as they are played. The step comes from the MIDI clock, so the
  sequencer has to send that; without it, it is that of 120 BPM. It can't know that the next note will slide, so there
  a gap stays, the pitch slides and the filter starts again. For a slide without a gap, set Gate Len to Full on the
  note before it (CC 91 at 127), and back on the next, or tie it (CC 105 at 32).
- **Unit** and **Quirk**: eight slightly different units, and how much of the difference to use.

In the tracker-cycles file the values are the real ones (`# dec 0.4`), except the cutoff: 40 is 100 Hz,
54 is 200, 67 is 400, 85 is 1000 and 101 is 2400.

| CC | Name | Parameter | Values |
| --- | --- | --- | --- |
| 20 | `wave` | Wave (oscillator) | 0 saw, 1 square |
| 21 | `sawcurve` | Saw Curve (oscillator) | 0 to 0.5 |
| 22 | `sqbias` | Square Bias (oscillator) | -0.5 to 0.5 |
| 23 | `sqslope` | Square Slope (oscillator) | 0 to 0.5 |
| 24 |  | Tune (oscillator) | -24 to 24 |
| 74 | `cutoff` | Cutoff (filter) | 20 to 10000 |
| 71 | `res` | Resonance (filter) | 0 to 1 |
| 77 | `env` | Env Mod (filter) | 0 to 1 |
| 81 | `dec` | Decay (filter) | 0.02 to 2 |
| 80 | `fatk` | Attack (filter) | 0 to 0.05 |
| 70 | `ftype` | Type (filter) | 0 Ladder, 1 Diode |
| 30 | `fdrive` | Diode Drive (filter) | 0.1 to 10 |
| 31 | `resmax` | Diode Res Limit (filter) | 0.03 to 0.4 |
| 25 | `accamt` | Accent | 0 to 1 |
| 26 | `accbuild` | Accent Build | 0 to 1 |
| 87 |  | Accent From | 1 to 128 |
| 27 | `slidetime` | Slide Time | 0.001 to 0.5 |
| 28 | `drive` | Drive | 0.1 to 10 |
| 29 | `asym` | Asymmetry | 0 to 0.6 |
| 54 | `drift` | Drift | 0 to 1 |
| 85 | `quirk` | Quirk | 0 to 1 |
| 86 | `unitnr` | Unit | 0 to 7 (0 is No. 1) |
| 88 |  | Step Slide | 0 Off, 1 On |
| 89 |  | Step Accent | 0 Off, 1 On |
| 90 |  | Step Octave | -2 to 2 |
| 91 | `gatelen` | Gate Len | 5 to 100 % of a sixteenth, 101 is Full |
| 84 |  | Volume | 0 to 2 |

### vap

| CC | Name | Parameter | Values |
| --- | --- | --- | --- |
| 22 | `wave1` | Shape 1 (oscillators) | 0 to 1 |
| 27 | `wave2` | Shape 2 (oscillators) | 0 to 1 |
| 21 | `pw` | PW 1 (oscillators) | -0.5 to 0.5 |
| 28 | `pw2` | PW 2 (oscillators) | -0.5 to 0.5 |
| 20 | `oscmix` | Mix (oscillators) | -1 to 1 |
| 25 | `coarse1` | Tune 1 (oscillators) | -36 to 36 in whole steps |
| 30 | `coarse2` | Tune 2 (oscillators) | -36 to 36 |
| 26 | `detune` | Detune (oscillators) | 0 to 100 in whole steps |
| 31 | `fine1` | Finetune (oscillators) | -100 to 100 |
| 84 |  | Reset 1 | 0 Off, 1 On |
| 85 |  | Reset 2 | 0 Off, 1 On |
| 86 | `ftype` | Type (filter) | 0 LP MG24, 1 LP OB24, 2 LP OB12, 3 LP SV24, 4 LP SV12, 5 HP OB24, 6 HP OB12, 7 HP SV24, 8 HP SV12, 9 BP OB24, 10 BP OB12, 11 BP SV24, 12 BP SV12, 13 Notch SV24, 14 Notch SV12 |
| 74 | `cutoff` | Cutoff (filter) | 20 to 20000 |
| 71 | `resonance` | Resonance (filter) | 0 to 1.5 |
| 77 | `fegdepth` | Env Amount (filter) | -1 to 1 |
| 46 | `mattack` | Attack (modulation envelope) | 0 to 10 |
| 47 | `egdecay` | Decay (modulation envelope) | 0 to 10 |
| 48 | `egsustain` | Sustain (modulation envelope) | 0 to 1 |
| 49 |  | Release (modulation envelope) | 0 to 10 |
| 75 | `attack` | Attack (amplifier envelope) | 0 to 10 |
| 72 | `ampdecay` | Decay (amplifier envelope) | 0 to 10 |
| 76 | `ampsustain` | Sustain (amplifier envelope) | 0 to 1 |
| 73 | `release` | Release (amplifier envelope) | 0 to 10 |
| 80 | `fattack` | Attack (filter envelope) | 0 to 10 |
| 81 | `fdecay` | Decay (filter envelope) | 0 to 10 |
| 82 | `fsustain` | Sustain (filter envelope) | 0 to 1 |
| 83 | `frelease` | Release (filter envelope) | 0 to 10 |
| 87 | `lforate` | Frequency (lfos) | 0 to 100 |
| 88 | `lfowave` | Waveform (lfos) | 0 Triangle, 1 Sin, 2 Ramp Up, 3 Ramp Down, 4 Square, 5 Rnd S&H |
| 89 | `lfokeysync` | Retrigger (lfos) | 0 Note, 1 One Shot, 2 Free Running |
| 90 | `lfo1sync` | Sync (lfos) | 0 Off, 1 On |
| 91 | `lfo2rate` | Frequency (lfos) | 0 to 100 |
| 92 | `lfo2wave` | Waveform (lfos) | 0 Triangle, 1 Sin, 2 Ramp Up, 3 Ramp Down, 4 Square, 5 Rnd S&H |
| 93 |  | Retrigger (LFO 2) | 0 Note, 1 One Shot, 2 Free Running |
| 94 | `lfo2sync` | Sync (lfos) | 0 Off, 1 On |
| 95 | `legatomode` | Glide Mode (glide) | 0 Always, 1 Overlap, 2 Legato, 3 Legato O. |
| 96 | `glide` | Glide Time (glide) | 0 to 3 |
| 97 | `tracking` | Note Track (filter) | -2 to 2 |
| 98 |  | Mix Env Amt | -2 to 2 |
| 99 |  | Volume | 0 to 2 |
| 100 | `oscsync` | Sync (oscillators) | 0 Off, 1 On |
| 23 | `noise` | Noise (oscillators) | 0 to 1 |
| 101 |  | Src 1 | 0 Env Amp, 1 Env Filter, 2 Env Aux, 3 LFO 1, 4 LFO 2 |
| 108 |  | Dest 1 | 0 Osc1 PW, 1 Osc2 PW, 2 Osc Mix, 3 Filter Cutoff, 4 Env Amp S, 5 Env Filter S, 6 Env Aux S, 7 Volume, 8 Osc1 Pitch, 9 Osc2 Pitch, 10 Env Filter D, 11 Noise, 12 Osc1 Shape, 13 Osc2 Shape |
| 109 |  | Amt 1 | -4 to 4 |
| 110 |  | Src 2 | 0 Env Amp, 1 Env Filter, 2 Env Aux, 3 LFO 1, 4 LFO 2 |
| 111 |  | Dest 2 | 0 Osc1 PW, 1 Osc2 PW, 2 Osc Mix, 3 Filter Cutoff, 4 Env Amp S, 5 Env Filter S, 6 Env Aux S, 7 Volume, 8 Osc1 Pitch, 9 Osc2 Pitch, 10 Env Filter D, 11 Noise, 12 Osc1 Shape, 13 Osc2 Shape |
| 112 |  | Amt 2 | -4 to 4 |
| 113 |  | Src 3 | 0 Env Amp, 1 Env Filter, 2 Env Aux, 3 LFO 1, 4 LFO 2 |
| 114 |  | Dest 3 | 0 Osc1 PW, 1 Osc2 PW, 2 Osc Mix, 3 Filter Cutoff, 4 Env Amp S, 5 Env Filter S, 6 Env Aux S, 7 Volume, 8 Osc1 Pitch, 9 Osc2 Pitch, 10 Env Filter D, 11 Noise, 12 Osc1 Shape, 13 Osc2 Shape |
| 115 |  | Amt 3 | -4 to 4 |
| 116 |  | Src 4 | 0 Env Amp, 1 Env Filter, 2 Env Aux, 3 LFO 1, 4 LFO 2 |
| 117 |  | Dest 4 | 0 Osc1 PW, 1 Osc2 PW, 2 Osc Mix, 3 Filter Cutoff, 4 Env Amp S, 5 Env Filter S, 6 Env Aux S, 7 Volume, 8 Osc1 Pitch, 9 Osc2 Pitch, 10 Env Filter D, 11 Noise, 12 Osc1 Shape, 13 Osc2 Shape |
| 118 |  | Amt 4 | -4 to 4 |
| 119 |  | Src 5 | 0 Env Amp, 1 Env Filter, 2 Env Aux, 3 LFO 1, 4 LFO 2 |

### wtfm

| CC | Name | Parameter | Values |
| --- | --- | --- | --- |
| 23 | `coarse1` | Ratio 1 (operators) | 0 to 47 in whole steps |
| 24 | `coarse2` | Ratio 2 (operators) | 0 to 47 in whole steps |
| 26 | `fine1` | Finetune 1 (operators) | -100 to 100 |
| 25 | `fine2` | Finetune 2 (operators) | -100 to 100 |
| 22 | `wave1` | Shape 1 (operators) | 0 to 1 |
| 27 | `wave2` | Shape 2 (operators) | 0 to 1 |
| 84 |  | Oversample | 0 Off, 1 On |
| 85 | `char1` | Character 1 (operators) | 0 Smoother, 1 Sharper, 2 Wilder, 3 Add 1, 4 Add 2, 5 Add 3, 6 Add 5, 7 Add 7, 8 Add 11 |
| 86 | `char2` | Character 2 (operators) | 0 Smoother, 1 Sharper, 2 Wilder, 3 Add 1, 4 Add 2, 5 Add 3, 6 Add 5, 7 Add 7, 8 Add 11 |
| 20 | `moddepth` | FM (operators) | 0 to 10 |
| 21 | `feedback` | Feedback 1 (operators) | 0 to 1 |
| 28 | `feedback2` | Feedback 2 (operators) | 0 to 1 |
| 29 |  | Fdbck 2 to 1 | 0 to 1 |
| 87 | `ftype` | Type (filter) | 0 LP MG24, 1 LP OB24, 2 LP OB12, 3 LP SV24, 4 LP SV12, 5 HP OB24, 6 HP OB12, 7 HP SV24, 8 HP SV12, 9 BP OB24, 10 BP OB12, 11 BP SV24, 12 BP SV12, 13 Notch SV24, 14 Notch SV12 |
| 74 | `cutoff` | Cutoff (filter) | 20 to 20000 |
| 71 | `resonance` | Resonance (filter) | 0 to 1.5 |
| 77 | `fegdepth` | Env Amount (filter) | -1 to 1 |
| 88 | `tracking` | Note Track (filter) | -2 to 2 |
| 46 | `mattack` | Attack (modulation envelope) | 0 to 10 |
| 47 | `egdecay` | Decay (modulation envelope) | 0 to 10 |
| 48 | `egsustain` | Sustain (modulation envelope) | 0 to 1 |
| 49 |  | Release (modulation envelope) | 0 to 10 |
| 75 | `attack` | Attack (amplifier envelope) | 0 to 10 |
| 72 | `ampdecay` | Decay (amplifier envelope) | 0 to 10 |
| 76 | `ampsustain` | Sustain (amplifier envelope) | 0 to 1 |
| 73 | `release` | Release (amplifier envelope) | 0 to 10 |
| 80 | `fattack` | Attack (filter envelope) | 0 to 10 |
| 81 | `fdecay` | Decay (filter envelope) | 0 to 10 |
| 82 | `fsustain` | Sustain (filter envelope) | 0 to 1 |
| 83 | `frelease` | Release (filter envelope) | 0 to 10 |
| 89 | `lforate` | Frequency (lfos) | 0 to 100 |
| 90 | `lfowave` | Waveform (lfos) | 0 Triangle, 1 Sin, 2 Ramp Up, 3 Ramp Down, 4 Square, 5 Rnd S&H |
| 91 | `lfokeysync` | Retrigger (lfos) | 0 Note, 1 One Shot, 2 Free Running |
| 92 | `lfo1sync` | Sync (lfos) | 0 Off, 1 On |
| 93 | `lfo2rate` | Frequency (lfos) | 0 to 100 |
| 94 | `lfo2wave` | Waveform (lfos) | 0 Triangle, 1 Sin, 2 Ramp Up, 3 Ramp Down, 4 Square, 5 Rnd S&H |
| 95 |  | Retrigger (LFO 2) | 0 Note, 1 One Shot, 2 Free Running |
| 96 | `lfo2sync` | Sync (lfos) | 0 Off, 1 On |
| 97 | `legatomode` | Glide Mode (glide) | 0 Always, 1 Overlap, 2 Legato, 3 Legato O. |
| 98 | `glide` | Glide Time (glide) | 0 to 3 |
| 99 |  | Volume | 0 to 2 |
| 100 |  | Src 1 | 0 Env Amp, 1 Env Filter, 2 Env Aux, 3 LFO 1, 4 LFO 2 |
| 101 |  | Dest 1 | 0 Op1 Pitch, 1 Op2 Pitch, 2 Op1 Shape, 3 Op2 Shape, 4 Op1 Fdbck, 5 Op2 Fdbck, 6 Fdbck 2 to 1, 7 FM, 8 Filter Cutoff, 9 Env Amp S, 10 Env Filter S, 11 Env Aux S, 12 Volume, 13 Env Filter D |
| 108 |  | Amt 1 | -4 to 4 |
| 109 |  | Src 2 | 0 Env Amp, 1 Env Filter, 2 Env Aux, 3 LFO 1, 4 LFO 2 |
| 110 |  | Dest 2 | 0 Op1 Pitch, 1 Op2 Pitch, 2 Op1 Shape, 3 Op2 Shape, 4 Op1 Fdbck, 5 Op2 Fdbck, 6 Fdbck 2 to 1, 7 FM, 8 Filter Cutoff, 9 Env Amp S, 10 Env Filter S, 11 Env Aux S, 12 Volume, 13 Env Filter D |
| 111 |  | Amt 2 | -4 to 4 |
| 112 |  | Src 3 | 0 Env Amp, 1 Env Filter, 2 Env Aux, 3 LFO 1, 4 LFO 2 |
| 113 |  | Dest 3 | 0 Op1 Pitch, 1 Op2 Pitch, 2 Op1 Shape, 3 Op2 Shape, 4 Op1 Fdbck, 5 Op2 Fdbck, 6 Fdbck 2 to 1, 7 FM, 8 Filter Cutoff, 9 Env Amp S, 10 Env Filter S, 11 Env Aux S, 12 Volume, 13 Env Filter D |
| 114 |  | Amt 3 | -4 to 4 |
| 115 |  | Src 4 | 0 Env Amp, 1 Env Filter, 2 Env Aux, 3 LFO 1, 4 LFO 2 |
| 116 |  | Dest 4 | 0 Op1 Pitch, 1 Op2 Pitch, 2 Op1 Shape, 3 Op2 Shape, 4 Op1 Fdbck, 5 Op2 Fdbck, 6 Fdbck 2 to 1, 7 FM, 8 Filter Cutoff, 9 Env Amp S, 10 Env Filter S, 11 Env Aux S, 12 Volume, 13 Env Filter D |
| 117 |  | Amt 4 | -4 to 4 |
| 118 |  | Src 5 | 0 Env Amp, 1 Env Filter, 2 Env Aux, 3 LFO 1, 4 LFO 2 |
| 119 |  | Dest 5 | 0 Op1 Pitch, 1 Op2 Pitch, 2 Op1 Shape, 3 Op2 Shape, 4 Op1 Fdbck, 5 Op2 Fdbck, 6 Fdbck 2 to 1, 7 FM, 8 Filter Cutoff, 9 Env Amp S, 10 Env Filter S, 11 Env Aux S, 12 Volume, 13 Env Filter D |
