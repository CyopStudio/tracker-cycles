# Polix — user manual

*Firmware: tracker-polix 1.0.11 for the original Polyend Tracker. Last updated 2026-12-01.*

Polix is a Metropolix-style performance sequencer built into the Tracker firmware. It runs **alongside** the normal
tracker sequencer on the same clock: your patterns keep playing, and Polix plays on top. Its notes, gates and
modulation go out over **MIDI**. Every jack of the original Eurorack module has a MIDI equivalent, so a MIDI-to-CV
converter can rebuild a modular setup, and any MIDI synth or DAW can be played directly.

Contents:
1. [Install](#1-install)
2. [How Polix thinks](#2-how-polix-thinks)
3. [Quick start](#3-quick-start)
4. [The Polix screen](#4-the-polix-screen)
5. [Stages page: programming the sequence](#5-stages-page-programming-the-sequence)
6. [Track page](#6-track-page)
7. [MOD page: modulation lanes](#7-mod-page-modulation-lanes)
8. [Global page: scale, CTRL knobs, AUX inputs, OUT A/B, Loopy](#8-global-page)
9. [Modulation in detail](#9-modulation-in-detail)
10. [Performance: Loopy, Stage Player, mutes, randomize, copy/paste](#10-performance)
11. [Presets](#11-presets)
12. [Preset chains](#12-preset-chains)
13. [Scales and user scales](#13-scales-and-user-scales)
14. [MIDI setup: Config > Polix MIDI](#14-midi-setup-config--polix-midi)
15. [Clock and transport](#15-clock-and-transport)
16. [Files on the SD card](#16-files-on-the-sd-card)
17. [Differences from the original module](#17-differences-from-the-original-module)
18. [Troubleshooting and known limits](#18-troubleshooting-and-known-limits)

---

## 1. Install

1. Copy `PolyendTracker_Polix_<version>.ptf` to the `/Firmware/` folder of the Tracker's SD card.
2. Copy `sd-card/System/Text/config_hints.txt` from the release to `/System/Text/` on the card. This gives the
   Config menu items their help texts.
3. On the Tracker: **Config > Firmware > Firmware update**, and pick the file.
4. Check **Config > Firmware > Current version**.

Polix creates its own folder, `/System/Polix/`, the first time it saves something. Your Tracker projects, samples
and settings are untouched. Updating to a newer Polix build keeps your Polix settings and presets.

To go back to the stock firmware, flash a stock `.ptf` the same way. The Polix files on the card are simply ignored.

---

## 2. How Polix thinks

**Two note tracks, one program.** Polix has two note tracks, **TRK 1** and **TRK 2**. Each one plays the **same 8-stage
program** (the "panel"):

| Panel row | What it is |
|---|---|
| **Pitch slider** | The pitch of each stage, quantized to the scale. |
| **Pulse count** | 1–8: how many clock pulses the stage lasts. |
| **Gate type** | **Hold** (one gate tied across all pulses and into the next stage), **Multi** (a gate on every pulse), **Single** (a gate on the first pulse only), **Rest** (no gate). |

Each track reads the panel in its own way: its own play order, length, clock division, swing, gate length, transpose,
and its own per-stage **EDIT lanes** (slide, skip, pitch override, gate override, ratchets, probability,
accumulator, CV, velocity). That is how two quite different lines come out of one program.

**Pulses.** One Polix pulse is one **16th note**, which is one tracker step. Polix counts pulses on the tracker's own
clock, whether that's internal or MIDI clock in.

**MOD lanes.** Eight extra 8-stage lanes of voltage-like values. Each lane can modulate a parameter on TRK 1, TRK 2
or both, and can also be sent out as a MIDI CC.

**Modulation sources.** Two **CTRL knobs** (you turn them with the jog wheel or MIDI CCs), three **AUX inputs**
(fed by MIDI CCs or notes), and the eight **MOD lanes**. Between them they reach 38 destinations.

**Outputs.** Each note track plays MIDI notes on its own channel, with slides as pitch bend or CCs. On top of that
there are the CV lanes, the MOD lanes, **OUT A/B**, the **MX gate expander** and **CLK OUT**. All of these go out
as MIDI messages you choose.

**"Volts".** Polix still works internally in the module's volt units: −5…+5 V, or 0…5 V for unipolar values, with
1 V per octave. When a value leaves as MIDI, 0 V is CC 64 for bipolar values, and the range spans CC 0–127.

---

## 3. Quick start

1. Connect a synth, or a MIDI monitor in your DAW, to the Tracker's **USB** or **MIDI out** jack.
2. Go to **Config > Polix MIDI** and set **Polix run = On**. TRK 1 plays on channel 1 and TRK 2 on channel 2 by default.
3. Press **Play**. Any pattern works, even an empty one. Polix plays its built-in demo sequence (or your last state).
4. Hold **Shift** and press **Pattern** to open the **Polix screen**. Press **Pattern** to go back to the pattern editor.
5. Hold a pad in the **top row** and turn the **jog wheel**: that stage's pitch moves through the scale.
6. Tap pads in row 2 (pulse count) and row 3 (gate type) to change the rhythm.
7. Press screen button **Track** and change **Play order**, for example to *Pendulum* or *Brownian*.
8. Open the **Presets** page (function pad, second row, column 12) and press **Shift + a pad** to save.

Polix autosaves everything a few seconds after you stop changing things, and comes back after a reboot.

---

## 4. The Polix screen

Open it with **Shift + Pattern** from any Tracker screen.

### Screen buttons (the 8 buttons under the display)

| Button | Function |
|---|---|
| **TRK 1 / TRK 2** | Select the track you're editing (EDIT lanes, Track page, pad playhead). |
| **Stages** | The Stages page: both tracks' 8 stages. |
| **Track** | The settings of the selected track. |
| **MOD** | The 8 MOD lanes. |
| **Global** | Scale, CTRL knobs, AUX inputs, OUT A/B, Loopy settings. |
| **Run: On/Off** | Polix's own run switch (the same as Config > Polix run). Turning it on while the tracker plays starts Polix on the next step; turning it off stops it on the next step. |
| **Reset** | Reset all tracks and lanes on the next pulse (also restarts a preset chain at link 1). |

### Other buttons

| Button | Function |
|---|---|
| **Jog wheel** | Change the selected value. **Shift + jog** = bigger steps. |
| **Up / Down** | Stages page: choose the EDIT lane. List pages: choose a row (Shift = a page at a time). |
| **Left / Right** | Stages page: choose a stage. MOD page: choose a lane. Presets/Chain page: banks 1–4 / 5–8. Scale page: copy target. |
| **Delete** | Reset the selected value, or the held pads' values, to its default. |
| **Play** | Tracker play/stop (Shift = song). |
| **Note + jog** | Turn the **CTRL 1** knob (on any page). |
| **Instr + jog** | Turn the **CTRL 2** knob (on any page). |
| **Copy (held)** | Copy/paste with the pads (see [10.6](#106-copy-and-paste)). On the Scale page, a press copies the scale. |
| **Insert** | Chain page: insert a link. |
| **Pattern / other module buttons** | Leave Polix as usual. |

### Pads

The 48 pads are 4 rows × 12 columns. **Columns 1–8 are the 8 stages.** What the rows do depends on the page, and
each page's section below describes it. **Columns 9–12 are function pads** and work on every page:

| | Column 9 | Column 10 | Column 11 | Column 12 |
|---|---|---|---|---|
| **Row 1** | LOOPY | Mute TRK 1 | Mute TRK 2 | Mute MOD lanes |
| **Row 2** | RAND (Chain page: CHAIN on/off) | MORPH | UNDO | PRESETS (Shift: CHAINS) |
| **Row 3** | SCALE page (Chain page: chain slot 1) | (Chain page: slot 2) | (Chain page: slot 3) | (Chain page: slot 4) |
| **Row 4** | (Chain page: slot 5) | (Chain page: slot 6) | (Chain page: slot 7) | (Chain page: slot 8) |

Pads light to show values. Brighter means "more", or on/active.

### Footer

The bottom line of the display shows the CTRL 1 and CTRL 2 knobs, the three AUX input voltages, the Loopy state, and
short messages (for example "Saved 3-5").

---

## 5. Stages page: programming the sequence

The display shows two rows of 8 boxes: TRK 1 on top, TRK 2 below. Each box shows:
- the stage's note
- its pulse count and gate type
- the value of the current **EDIT lane**

The playing stage is orange, and the selected stage has a blue frame. Skipped stages show **x**, and stages outside
the track's length are dimmed.

### Pads (columns 1–8 = stages 1–8)

| Row | Lane | Tap | Hold + jog |
|---|---|---|---|
| 1 (top) | **Pitch slider** | select the stage | move the pitch by scale degrees (Shift = octaves) |
| 2 | **Pulse count** | +1 (8 wraps to 1) | up / down |
| 3 | **Gate type** | Hold → Multi → Single → Rest | up / down |
| 4 | **EDIT lane** of the selected track | toggle (Slide, Skip, CV gate) | change the value |

- **Hold several pads and turn the jog** to change them all at once, like grabbing a handful of sliders.
- **Jog with no pad held** edits the EDIT lane of the selected stage. Left/Right move the selected stage.
- **Delete** resets the EDIT lane value of the selected (or held) stages.

The panel rows (pitch, pulse count, gate type) are **shared by both tracks**. The EDIT lanes belong to the
**selected track** (TRK 1 / TRK 2 buttons).

### EDIT lanes (Up/Down to choose; shown in the header)

| Lane | Values | What it does |
|---|---|---|
| **Slide** | on / off | Glide into this stage (Analog / Tempo slide), or out of it (Acid). |
| **Skip** | on / off | The stage doesn't exist for this track's order and length. |
| **Pitch** | `--` or C0–C5 | A fixed pitch that replaces the slider (the first detent starts from the current note). |
| **Gate** | `--`, Rest, 1–99 %, 100 % | Replaces the track's gate length for this stage; Rest silences it. |
| **Ratchet** | 1–8 | Repeats within the gate (see Track page > Ratchets). |
| **Probability** | 0–100 % | Chance that the stage plays. A failed roll counts as a rest for the accumulator. |
| **Accum** | −28…+28 | Scale degrees added on every trigger (see [6.4](#64-accumulator-lim)). |
| **CV** | −5…+5 V (0…5 V unipolar, or high/low) | A per-stage control value. It goes out on the track's CV→CC, to OUT A/B, or becomes velocity. |
| **Velocity** | `--` or 1–127 | The note velocity for this stage. `--` uses the track's Velocity setting. The first detent from `--` lands on 100. |

---

## 6. Track page

A list of the selected track's settings. **Up/Down** pick a row, the **jog** changes it (Shift = big steps), and
**Delete** sets the default.

### 6.1 ORDER, LEN, DIV, SWING

| Row | Range | Meaning |
|---|---|---|
| **Play order** | 21 orders | Linear, Ping Pong (ends repeated), Pendulum (ends not repeated), Odd/Even, Jump by 2/3/4/5, Hopscotch, Arp 3 Shift −1, Arp 4 Shift −2, Arp 4 Shift −1, Converge, Diverge, Growing, Shrinking, Pedal Point, Brownian (50 % forward, 25 % stay, 25 % back), Shuffle (a random order that repeats, re-shuffled on reset), Quasi Random (no immediate repeats), Random. |
| **Direction** | Forward / Reverse | Reverse mirrors the order. |
| **Stages** | 1–8 | How many stages the track uses. |
| **Offset** | 0–7 | Where the track starts (wraps past stage 8). |
| **Pulses** | Auto / 1–64 | With a number, the track resets after that many pulses, even mid-stage. Auto runs until a reset. |
| **Clock div** | /1–/64 | Divides the pulse clock for this track. |
| **Pulse count div** | /1–/8 | Multi stages: groups pulses into longer gates (5 pulses ÷ 2 → gates of 2, 2, 1). |
| **Swing** | 50–78 % | Delays every second pulse of this track (its own swing, separate from the tracker's). |

### 6.2 SLIDE and GATE

| Row | Range | Meaning |
|---|---|---|
| **Slide amount** | 0–100 | Slide time. |
| **Slide type** | Analog / Tempo / Acid | **Analog**: a constant time. **Tempo**: scales with the tempo. **Acid**: the slide happens at the start of the next stage, and the slid stage holds its gate. |
| **Gate length** | 1–99 %, Hold | The length of each gate, as a percentage of a pulse (or of the note, with gate stretching). |
| **Gate scale** | 0–100 % | Scales the gate length and the per-stage Gate overrides. |

### 6.3 Track menu

| Row | Range | Meaning |
|---|---|---|
| **Transpose** | ±60 semitones | Shifts the whole track. |
| **Slider octaves** | 1–4 | The range of the pitch sliders. |
| **Slider dir** | Normal / Inverted | Flips the sliders. |
| **Pulse count** | Switch / 1–8 | Switch = use the panel; a number forces every stage to that many pulses. |
| **Gate type** | Switch, Single, Sngl+Rst, Multi, Multi+Rst, Hold, Hold+Rst | Override the panel gate types (the "+Rst" variants keep Rest stages as rests). |
| **Gate stretching** | Off / On | On: the gate length is a percentage of the whole note (the stage, or a Multi group) instead of one pulse. |
| **Ratchets** | Multiply / Pulse / Gated | With stretching on: **Multiply** spreads the ratchets over the note, **Pulse** fits them into the first pulse, **Gated** repeats them at that rate while the gate is high. With stretching off, each pulse is divided into that many gates. |
| **Rest pitch** | Hold / Update | What pitch a rest stage leaves behind. (Over MIDI, Update shows up on the next note.) |
| **Global reset** | On / Off | Off: the Reset button doesn't reset this track. |
| **Velocity** | 50 / 75 / 100 / Track CV | The default velocity. Track CV takes it from the CV lane (bipolar: −5 V = 0, 0 V = 64, +5 V = 127; unipolar: 0–5 V = 0–127). The per-stage **Velocity** lane overrides it. |
| **Mute** | Off / On | Mutes the track on the next pulse (the same as the mute pads). |

### 6.4 Accumulator (LIM)

The accumulator adds a stage's **Accum** amount (in scale degrees) each time it triggers, so melodies climb or fall
over time.

| Row | Range | Meaning |
|---|---|---|
| **Positive limit / Negative limit** | 1–28 | The largest offset up / down. |
| **Mode** | Stage / Track | **Stage**: every stage has its own counter. **Track**: all stages add to one shared offset that the whole track plays (C D E F → D E F G → …). |
| **Order** | Wrap / Pendulum / Random / Hold | What happens at a limit. Wrap jumps back, Pendulum bounces, Random drunk-walks, Hold stays. |
| **Polarity** | Unipolar / Bipolar | Unipolar wraps back to 0, Bipolar to the opposite limit. |
| **Reset** | Manual / Auto / Aux-Mod | When the counters return to 0. **Manual**: Reset or stop. **Auto**: whenever the sequence resets. **Aux-Mod**: only by the Accum Reset modulation. |

The EDIT lane **Accum** sets the amount per stage. Its trigger (once per stage, per pulse or per ratchet) follows the
stage's gate type: Rest stages and failed probability rolls never accumulate, and Hold stages accumulate once per visit.

### 6.5 TYPE

**CV type**: Bipolar (−5…+5 V) / Unipolar (0…5 V) / Gate Toggle (on/off). It applies to the track's CV lane.

---

## 7. MOD page: modulation lanes

Eight lanes of 8 stages. **Left/Right** (or pad row 3) choose the lane. The top of the display shows the lane's 8
stage values; the list below shows its settings.

### Pads

| Row | What | Tap | Hold + jog |
|---|---|---|---|
| 1 | **Stage values** | gate lanes: toggle the stage | change the value (Shift = coarse) |
| 2 | **Ramp** per stage (glide from the previous value over the stage) | toggle | – |
| 3 | **Lane select** 1–8 (lit = the lane has a destination) | select | – |
| 4 | **Lane mute** 1–8 (lit = muted) | toggle | – |

Hold row-1 pads and press **Delete** to clear those stages.

Values are shown and edited **in the destination's units**:
- semitones for Pitch Pre / Post / Offset and Root
- octaves for Octave
- steps of the parameter for continuous destinations (for example "+2" on Stages Len)
- `On` / `--` for gate destinations
- volts when the lane has no destination

### Lane settings

| Row | Meaning |
|---|---|
| **Destination** | What the lane modulates (any of the 38 destinations, see [9.2](#92-destinations)). |
| **Tracks** | TRK 1 / TRK 2 / TRK 1+2. |
| **Play order, Direction, Stages, Offset, Pulses, Clock div** | Like a track's ORDER / LEN / DIV. Each lane runs at its own speed and in its own order. |
| **CV type** | Bipolar / Unipolar / Gate Toggle. |
| **Mute** | Off / On. |

Each lane can also go out as a MIDI CC (Config > Polix MIDI > MOD lane n channel / CC), whether or not it has a
destination.

---

## 8. Global page

| Group | Rows |
|---|---|
| **SCALE** | **Scale** (49 factory scales, then User 1-1 … 10-10), **Root** (C–B). |
| **SETUP** | **Bottom pitch** (Root, or C–B: the lowest note of the sliders), **Total pulses** (`--` / 1–1024: after this many pulses everything resyncs; also sets preset-chain link lengths). |
| **CTRL 1, CTRL 2** | **Parameter**, **Tracks**, **Knob** (0–127, 64 = noon). |
| **AUX X, Y, Z** | **Destination**, **Tracks**, **Amount** (−100…+100 %, the attenuverter). |
| **OUT A, OUT B** | **Output** type, **Source** (track or lane, depending on the type). |
| **LOOPY** | **Loop pulses** (Auto / 1–64), **Loop target** (Current track / TRK 1+2). |

---

## 9. Modulation in detail

### 9.1 How the sources combine

- **AUX inputs and MOD lanes** add an **offset** to the programmed value. ±5 V spans the destination's whole range.
  Gate destinations switch on above 1.5 V.
- **CTRL knobs** come in three kinds:
  - **"±" parameters** (Octave ±, Prob ±, …) offset the value the same way. Noon (64) means no change.
  - **Plain parameters** (Gate Length, Swing, Stages Len, …) **set** the stored value directly: fully counter-clockwise
    is the minimum, fully clockwise the maximum. It works as if that parameter had its own knob.
  - **Tri-state parameters** (Accum Dir, Accum Polar) have counter-clockwise / noon / clockwise positions.
- Defaults: **CTRL 1 = Gate Length**, **CTRL 2 = Slide Amount**, both on TRK 1+2.

### 9.2 Destinations

**Gates** (on while high): Accumulate (allow accumulation), Accum Reverse (the accumulated offset plays mirrored,
+3 → −3), Accum Invert (new accumulations go the other way), Accum Mode (flips Stage/Track), Accum Polar (flips
Unipolar/Bipolar), Mute (flips the mute), Skip Invert (skipped stages play and the others are skipped; the track
resets), Slide (every stage slides), Slider Invert, Direction (reverse), Trk Out Swap (TRK 1 and TRK 2 swap their
outputs, including OUT A/B and MX), Loopy (loops from stage 1, see [10.2](#102-loopy)).

**Triggers** (on a rising edge): Reset, Accum Reset.

**Continuous**: Clock In Div, Gate Length, Gate Scale, Loopy Pulses, Loopy Offset, Play Order, Probability,
Pulse Count, Pulse Div, Pulses Len, Ratchet, Slide Amount, Slider Range, Stages Len, Stage Offset, Swing, Velocity.

**Pitch**:
- **Pitch Pre**: before the quantizer, 1 V per octave, stays in the scale.
- **Pitch Post**: after the quantizer, in whole semitones, can leave the scale.
- **Pitch Offset**: after the quantizer, unquantized, sent as pitch bend.
- **Octave**: whole volts.
- **Root**: 1 V per octave; beyond an octave only the note name counts.
- **Scale (User)**: one user scale per volt, within the bank of the locked user scale.

**BPM (INT)** is listed but does nothing: the tracker owns the tempo.

### 9.3 CTRL parameters

None, Accum Dir (clockwise accumulate / noon freeze / counter-clockwise reverse), Accum Mode, Accum Polar
(clockwise unipolar / noon bipolar / counter-clockwise unipolar with inverted amounts), BPM (INT), Clock Div In,
Direction ± (clockwise forward / counter-clockwise reverse), Gate Length, Gate Scale, Octave ±, Pitch Offset ±,
Pitch Post ±, Pitch Pre ±, Play Order, Prob ±, Pulse Count ±, Pulse Div, Pulses Len, Ratchet ±, Root ±,
Scale (User) ±, Skip Invert ±, Slide Amount, Slider Invert ±, Slider Range, Stages Len, Stages Offset, Swing,
Trk Out Swap ±, Velocity ±.

Turn the knobs with **Note + jog** (CTRL 1) and **Instr + jog** (CTRL 2), or with MIDI CCs
(Config > Polix MIDI > CTRL channel, CTRL 1 CC, CTRL 2 CC).

### 9.4 AUX inputs

The three AUX inputs are fed from MIDI (Config > Polix MIDI). Each one has a channel and a source:
- **CC**: 0 = −5 V, 64 = 0 V, 127 = +5 V.
- **Note gate**: +5 V while the chosen note is held.
- **Note pitch**: any note on the channel, 1 V per octave from the "0 V = MIDI note".

The destination, tracks and **Amount** (the attenuverter) are set on the Global page and saved with the preset.

### 9.5 OUT A and OUT B

Two assignable outputs, sent over MIDI. Each has an output type and a source:

| Output | Source | Sends |
|---|---|---|
| Ctrl 1 ± / Ctrl 1 + / Ctrl 2 ± / Ctrl 2 + | – | the knob as bipolar / unipolar CC |
| CV | track | the track's CV lane |
| First Pulse | track | a trigger on the first pulse of the sequence (needs LEN Pulses, or a reset) |
| Last Pulse | track | a trigger on the last pulse before a LEN Pulses reset |
| MOD Clock | lane | the lane's clock |
| Mod | lane | the lane's value |
| New Stage | track | a trigger on every new stage |
| Reset | – | a trigger on every global reset |
| Root | track | the root as volts (unipolar CC) |
| Run | – | a gate while Polix runs |
| Slider 0-5V | track | the current stage's slider position |
| Slider (Range) | track | the same, scaled by Slider octaves and direction |
| Velocity | track | the track velocity |
| Mod Trigs | track | a trigger when the track's CV lane goes high |

Defaults: OUT A = CV of TRK 1, OUT B = First Pulse of TRK 1.

Voltages go out as the OUT's CC. Gates and triggers go out as the **gate note** if one is set (note on/off), or else
as the CC (127 / 0). A trigger lasts about 3 ms. Set the channel, CC and gate note in Config > Polix MIDI.

---

## 10. Performance

### 10.1 Mutes

The **Mute TRK 1 / TRK 2 / MOD** function pads (row 1, columns 10–12) mute on the next pulse. A muted track closes its
gates and holds its pitch. The MOD pad mutes all lanes, or unmutes them if any were muted. Mutes are saved with the
preset.

### 10.2 Loopy

Tap **LOOPY** (row 1, column 9). On the Stages, Track and Global pages, the top pad row (stages 1–8) turns into the
**loop row**. The other pages keep their own pad layouts.

**While running:**
- **1 finger:** hold a stage. From the next pulse it repeats (Loop pulses = Auto), or plays Loop pulses pulses
  forward from that stage and wraps.
- **2 fingers:** hold two stages. Polix loops linearly between them, left to right (right to left if the track's
  Direction is Reverse).
  - Auto: every looped stage plays all its pulses.
  - A Loop pulses number: the loop wraps after that many pulses (fewer than the span cuts it short; more wraps around).
- Loopy ignores skips and keeps pulse counts, clock division and swing.
- **Release:** the sequence carries on where it would have been. It kept running underneath the whole time.

**Latching:**
- Latch: tap **LOOPY** while holding, or leave the Polix screen while holding.
- With a loop latched, holding new stages replaces it.
- Tap **LOOPY** to unlatch. Tap it with nothing held or latched to leave Loopy mode.

**Settings:** Global page > LOOPY: **Loop pulses** and **Loop target** (the current track, or both). The footer shows
"LOOPY 2-5 (latched)" and so on.

**Hands-free:** the **Loopy** destination loops from stage 1 while its gate is high. **Loopy Offset** moves the start
stage and **Loopy Pulses** changes the length.

### 10.3 Stage Player

With Loopy mode on and Polix **stopped** (or Run off), the loop row plays stages like a keyboard. A pad plays its
stage's pitch (or override), velocity and CV for as long as you hold it. Slides use Analog timing.

### 10.4 Randomize, morph, undo

Function pads row 2, columns 9–11: **RAND**, **MORPH**, **UNDO**. They act on the page you're on:

| Page | Changes |
|---|---|
| Stages | the current EDIT lane of the selected track. **Shift +** RAND/MORPH: the panel (sliders, pulse counts, gate types) |
| Track | all the track's settings except LEN Pulses and Mute |
| MOD | the selected lane's stage values |
| Global, Presets, Chain, Scale | nothing |

- **RAND** picks random values. Random pitch overrides snap to the scale.
- **MORPH** makes small changes:
  - On/off values flip 20 % of the time.
  - Values with fewer than 10 options move by ±1, 20 % of the time.
  - Larger ranges always move by 1–10 % of their range.
  - `--` values stay `--`.
- **UNDO** brings back how the page was before the first RAND/MORPH. Any hand edit (jog, tap, Delete, paste) starts
  fresh, so UNDO never undoes your own edits.

### 10.5 Velocity per stage

Use the **Velocity** EDIT lane (`--` = the track's Velocity setting). A CTRL / AUX / MOD lane on **Velocity** still
pushes all stages up or down on top of the per-stage values.

### 10.6 Copy and paste

Hold the Tracker's **Copy** button:
- Press a **source pad**, then press **target pads in the same row** to paste. The row decides what is copied: row 1
  pitch slider, row 2 pulse count, row 3 gate type, row 4 the EDIT lane.
- **MOD page:** row 1 copies a stage value (with its ramp). **Row 3 copies a whole lane** to another lane.
- **Copy + TRK 1, then TRK 2** (or the other way round): on the Stages page, copies all stage lanes. On the Track
  page, copies all track settings (not the stages or Mute).

---

## 11. Presets

64 presets, 8 banks × 8 slots. They're saved on the SD card and shared across all Tracker projects. A preset holds
everything on the Stages, Track, MOD and Global pages (panel, both tracks, all lanes, scale and root, Total pulses,
CTRL / AUX / OUT A/B assignments, Loopy settings, mutes).

Open the **Presets** page with the **PRESETS** function pad (row 2, column 12; tap again to leave).

- **The display** shows all 64 slots:
  - bright = saved, dim = empty
  - blue frame = the preset in use
  - blinking orange = queued to load
- **The pads** show **4 banks at a time**: pad rows 1–4 = banks 1–4. **Left/Right** switch to banks 5–8 (the bank
  numbers on the left light up).

| Action | How |
|---|---|
| **Load** | tap a slot (it loads when you release) |
| **Save** | **Shift + tap**. A used slot asks for a second Shift + tap; saving over the preset in use doesn't ask. |
| **Clear** | hold a slot and press **Delete** |
| **Cancel a queued load** | tap the queued slot again, or an empty slot |

**Load delay** (list row; Up/Down + jog):

| Setting | The new preset loads… |
|---|---|
| **Instant** | on the next pulse |
| **Queue pulses** | at the next multiple of **Queue pulses** pulses since the last reset. With Queue pulses `--`: when you press Reset. |
| **Total pulses** | when the playing preset's Total pulses comes round. With Total pulses `--`, it behaves like Queue pulses. |

- While Polix is stopped, loads happen at once. Loading a preset resets the sequence.
- You can't save while a load is queued, or while a chain is on.

**MIDI Program Change:** set Config > Polix MIDI > **Preset PC channel**. Programs 0–63 load slots 1-1 … 8-8
(bank × 8 + slot) and follow the Load delay. (Your DAW may number programs 1–64.)

**Autosave:** the state you're working on is saved about 3 seconds after you stop changing things, and comes back
after a reboot. This is separate from the 64 presets; nothing is overwritten unless you save.

---

## 12. Preset chains

A chain plays presets one after another: a song structure.

Open the **Chain** page with **Shift + PRESETS**. The list shows the working chain (up to 32 links): link number,
preset, repeats (×1–64) and mutes (M1 = TRK 1, M2 = TRK 2, MOD). The last row is **+ new link**. Up/Down select a row.

| Action | How |
|---|---|
| **Add links (Quick Chain)** | select **+ new link** and tap preset pads (same layout as the Presets page; Left/Right = banks 5–8). Each tap appends a link. Tapping the same preset again straight away adds a repeat instead. |
| **Change a link's preset** | select the link, tap a preset pad |
| **Repeats** | jog (Shift = steps of 8) |
| **Link mutes** | the Mute TRK 1 / TRK 2 / MOD pads set the selected link's mutes. On the **+ new link** row they set the mutes for the next links you add. |
| **Insert / delete a link** | **Insert** inserts a copy of the selected link; **Delete** deletes it |
| **Clear the chain** | **Shift + Delete** |
| **Chain on / off** | the **CHAIN** pad (row 2, column 9, where RAND normally is) |

**Playing a chain:** turn it on and press Play.
- Link 1 loads, and each link plays its preset for **Total pulses × repeats**.
- If the preset's Total pulses is `--`, Queue pulses × repeats is used instead. If both are `--`, the link holds
  until Reset.
- Then the next link's preset loads (resetting the sequence), with the link's mutes applied. After the last link the
  chain loops.
- Stop or Reset goes back to link 1. The playing link is shown in orange.
- While the chain is on, presets are read-only (no load, save or clear), and the chain can't be edited.

**Chain slots:** 8 saved chains on the pads in rows 3–4, columns 9–12:

| Action | How |
|---|---|
| **Load** | tap (only while the chain is off) |
| **Save** | **Shift + tap** (a used slot asks for a second Shift + tap) |
| **Clear** | hold + **Delete** |

Pad brightness: bright = saved, brightest = the one loaded. The working chain itself is autosaved.

---

## 13. Scales and user scales

**Scales:** 49 factory scales, plus 100 **user scales** (User 1-1 … 10-10). Choose them on the Global page or the
Scale page. The factory scales:
- the Major modes
- the Melodic Minor modes
- the Harmonic Minor modes
- the pentatonics, Whole Tone, the diminished scales, Minor Blues and Chromatic
- world scales
- 14 chord scales

**Bottom pitch** (Global page) sets the lowest note of the sliders: the root, or a fixed note.

### Scale page (SCALE function pad: row 3, column 9)

- **The display** shows a piano: the scale's notes in blue, the root in orange. List rows: **Scale**, **Root**,
  **Lock (User mod)**.
- **Pad rows 2–3 are a piano keyboard:** row 3 = white keys C D E F G A B (columns 1–7), row 2 = the black keys above
  them. Tap a key to add or remove the note. This works on **user scales** only; factory scales are read-only.
- **Edit a factory scale:** press **Copy**. The scale (notes and root) is copied into the user slot shown in the
  header (Left/Right pick the slot, Shift = jump 10), and that user scale is selected, ready to edit.
- **Root** on a user scale changes that scale's own root (user scales keep their roots).
- **Lock** marks the current user scale as "0 V" for **Scale (User)** modulation, which then steps through the
  scales in the same bank.
- **MIDI Root channel:** a note-on sets the root (factory scales only; see [14](#14-midi-setup-config--polix-midi)).

User scales are global (not part of a preset) and are saved with the autosave.

---

## 14. MIDI setup: Config > Polix MIDI

All Polix MIDI settings are on one Config page. They're global, not per preset. A CC number of 0 means "off".

### Output basics

| Item | Default | Meaning |
|---|---|---|
| **Polix run** | Off | Polix plays while the tracker plays (same as the Run button). |
| **MIDI out port** | USB + jack | Off / USB / MIDI jack / USB + jack. |
| **Track 1 channel / Track 2 channel** | 1 / 2 | Note output of each track (Off = silent). |
| **0 V = MIDI note** | 24 | The MIDI note sent for pitch C0 (0 V). Match it to your converter or synth. |
| **Pitch bend range** | 2 | Semitones. **Must match the receiving synth / converter** (used for slides and Pitch Offset). |
| **Track 1/2 slide** | Pitch bend | **Pitch bend**: glides with pitch bend (jumps if the interval is larger than the bend range). **CCs**: the slide CC is 127 on slid notes, 0 otherwise. **Off**. |
| **Track 1/2 slide CC** | 0 | The CC for the CCs slide mode. |
| **Track 1/2 CV lane CC** | 0 | Sends the track's CV lane as a CC on the track's channel. |
| **MOD lane 1–8 channel / CC** | Off / 20–27 | Sends each lane's value as a CC. |
| **CC/bend interval ms** | 10 | The minimum time between two updates of one CC or bend. Raise it if the 5-pin jack gets too busy. |

Notes overlap for legato (new note on, then old note off), so a converter's gate stays high on tied stages.

### Inputs

| Item | Default | Meaning |
|---|---|---|
| **MIDI in port** | USB + jack | Where Polix listens for AUX, CTRL and Root. (Incoming notes and CCs still reach the tracker too.) |
| **AUX X/Y/Z channel** | Off | The input's MIDI channel. |
| **AUX X/Y/Z source** | CC | **CC** (0 = −5 V, 64 = 0 V, 127 = +5 V) / **Note gate** (the chosen note held = high) / **Note pitch** (any note, 1 V/oct from the 0 V note). |
| **AUX X/Y/Z CC / note** | 16 / 17 / 18 | The CC number, or the note for Note gate. |
| **CTRL channel / CTRL 1 CC / CTRL 2 CC** | Off / 14 / 15 | CCs that turn the CTRL knobs. |
| **Preset PC channel** | Off | Program Change 0–63 loads presets. |
| **Root channel** | Off | A note-on sets the root (factory scales only). |

### OUT A/B, MX, CLK OUT

| Item | Default | Meaning |
|---|---|---|
| **OUT A/B channel** | Off | Where OUT A / OUT B go. |
| **OUT A/B CC** | 1 / 2 | The CC for voltages (and for gates/triggers without a note). |
| **OUT A/B gate note** | 0 | If set, gates and triggers use this note instead of the CC. |
| **MX channel** | Off | The MX gate expander, as 8 MIDI gates. |
| **MX messages** | Notes 35-42 | Or CC 102-109. |
| **MX mode** | Transport A | See below. |
| **MX track / lane** | TRK 1 / Lane 1 | The source for Stage Num (track) and Mod Stage Num (lane). |
| **CLK OUT channel / note / CC** | Off / 0 / 0 | A clock trigger (the note if set, else the CC). |
| **CLK OUT div - 1** | 0 | The division minus one: 0 = every pulse (/1), 3 = /4, … 255 = /256. |
| **CLK OUT offset** | 0 | How many pulses late (keep it below the division). |

**MX modes** (gates 1–8):

| Mode | Gates |
|---|---|
| Transport A | 1 run, 2 reset, 3 /1, 4 /2, 5 /4, 6 /4 (+2 offset), 7 /8, 8 /16 |
| Transport B | 1 run, 2 reset, 3 /1, 4 /3, 5 /4, 6 /5, 7 /8, 8 /16 |
| Transport C | 1 run, 2 reset, 3 ×4, 4 ×2, 5 ×1, 6 /2, 7 /4, 8 /8 |
| Prob Clocks | 1–4 = ×1 clock at 100 / 75 / 50 / 25 %, 5–8 = /2 clock at 100 / 75 / 50 / 25 % |
| Mod Clocks | the 8 MOD lane clocks |
| Stage Num | gate n is high while stage n plays on the chosen track (muted track = no gates) |
| Mod Stage Num | the same for the chosen MOD lane |
| Mod Gate | gate n is high while MOD lane n's value isn't 0. Velocity (or CC value) = the value. |
| Mod Trig | a trigger when lane n steps to a non-zero value |

Clocks count Polix pulses (16ths) since the last reset.

### CC learn

While Polix is **stopped**, editing a MOD lane value or a CV lane value sends that lane's CC once. Use it to MIDI-learn
the control in your synth or DAW.

### Using a MIDI-to-CV converter

- **Track pitch:** set the converter's note-to-CV so that "0 V = MIDI note" gives 0 V, and its pitch-bend range to
  Polix's **Pitch bend range**.
- **Track gates:** these are the note gates.
- **CV lanes, MOD lanes, OUT A/B:** map their CCs to CV outputs; 64 = 0 V for bipolar values.
- **Triggers:** map MX and CLK OUT notes to gate outputs.

---

## 15. Clock and transport

- Polix runs on the **tracker's clock**: internal tempo, or MIDI clock in (Config > MIDI). One pulse is one 16th note.
- The tracker's **Play** starts both the patterns and Polix. Polix's **Run** switch decides whether Polix plays along.
  **Stop** stops both and releases every Polix note.
- **MIDI clock out and transport** come from the tracker's own Config > MIDI settings. Polix doesn't send a second
  clock.
- The tracker's swing doesn't affect Polix. Each Polix track has its own swing.
- **Reset** (screen button) resets Polix on the next pulse. It doesn't touch the pattern position.

---

## 16. Files on the SD card

Everything lives in `/System/Polix/`:

| File | Contents |
|---|---|
| `Presets/P11.plx` … `P88.plx` | The 64 presets (bank, slot). |
| `Chains/C1.plx` … `C8.plx` | The 8 saved chains. |
| `chain.plx` | The working chain (autosave). |
| `live0.plx`, `live1.plx` | The autosaved state: current preset, user scales and settings. Two files are written in turn, so a power cut can't lose both. |

The files have a checksum. A damaged file is ignored rather than crashing anything. Back up the folder to keep your
work; copy it back to restore it.

---

## 17. Differences from the original module

- **No CV jacks:** every input and output is MIDI. Clock and reset come from the tracker.
- **No physical sliders or switches:** the panel is a stored layer you edit with the pads and jog. The
  Pitch Load / Switch Load / Sync-to-Panel pickup options don't exist, because presets always load the panel.
- **Extra per-stage Velocity lane:** the module only offers velocity from the CV lane.
- **Accum Reverse** plays the accumulated offset mirrored while its gate is high (+ becomes −).
- **OUT A/B assignments are saved with the preset** (on the module they're global).
- **No BPM modulation and no tap tempo or BPM screen:** the tracker owns the tempo.
- **Not available:** the tuner, SysEx backup (copy the SD folder instead), stage-button shortcuts and encoder-confirm.
  Jog changes apply at once.
- **Two tracks only,** as on the module. The tracker's own 16 tracks keep running beside Polix.

---

## 18. Troubleshooting and known limits

| Symptom | Fix |
|---|---|
| No Polix notes | Config > Polix MIDI: **Polix run** On, the **MIDI out port** includes your connection, the track channels aren't Off, and the tracker is playing. Check that the tracks aren't muted (mute pads) and that the tracks' Stages / Skip leave something to play. |
| Notes sound wrong after a slide | Set the synth's pitch-bend range to Polix's **Pitch bend range**, or use **slide = CCs**. |
| Notes are an octave or more off | Adjust **0 V = MIDI note**, or the track's Transpose. |
| Stuck notes on the 5-pin jack | Raise **CC/bend interval ms**, and give lanes you don't need channel Off (the jack is limited to ~1000 messages/s). |
| A preset won't load | A chain is on (presets are read-only then), or the slot is empty. With Load delay = Queue pulses `--`, press Reset. |
| MIDI arrives earlier than the Tracker's audio in a DAW | This is the DAW / audio-interface latency, not Polix (it happens with the stock sequencer too). Use the DAW's track delay on the MIDI track. |
| Polix doesn't follow external clock | Set Config > MIDI > Clock in to USB or jack, and start the external sequencer. |

**Known limits:**
- AUX inputs can't use pitch bend (the Tracker's MIDI input drops it).
- The CTRL "BPM (INT)" parameter does nothing.
- Preset files are checked by version: if a future update changes the format, that build converts older presets
  automatically.
