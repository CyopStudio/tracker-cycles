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

---

# Phase 3: the Polix screen (Shift + Pattern), first cut

Flash the new `build/PolyendTracker_Polix_1.0.0.ptf`.

**Open it:** hold **Shift** and press **Pattern** (from any screen). **Pattern** alone goes back to the pattern editor, and
the other module buttons work as usual.

**Screen:**
* The two rows of 8 boxes are TRK 1 and TRK 2. Each box shows:
  * the stage note
  * the pulse count and gate type
  * the value of the current EDIT lane
* The playing stage is orange, and the selected stage has a blue frame.
* Skipped stages show an "x". Stages outside the LEN range are dimmed.

**Screen buttons:** TRK 1 · TRK 2 · < Lane · Lane > · Run: On/Off · Reset

**Pads** (columns 1-8 = stages 1-8; the top row is assumed to be row 1, so please tell me if it's upside down):
| Row | What | Tap | Hold pad(s) + jog |
|---|---|---|---|
| 1 (top) | pitch "slider" | select the stage | move by scale degrees (Shift = octaves) |
| 2 | pulse count | +1 (8 → 1) | up/down |
| 3 | gate type | Hold → Multi → Single → Rest | up/down |
| 4 | current EDIT lane of the selected track | toggle (Slide, Skip, CV gate) | change the value |

* Jog with no pad held: edits the EDIT lane of the selected stage (Left/Right pick the stage, Up/Down pick the lane).
* **Delete:** clears the lane value of the selected (or held) stages.
* **Play:** tracker play/stop (Shift = song).
* Pad brightness shows the values; on row 1 the playing stage is full brightness.

**Please check:**
* Does Shift+Pattern open the screen from every screen, including the pattern editor and the file browser?
* Are the pad rows oriented as described?
* Does the jog feel right, or is it too slow or too fast for sliders?
* Are the screen and the pads readable and responsive while playing?
* Anything that crashes or freezes.

---

# Phase 4: Track and Global pages

**Screen buttons are new:** TRK 1 · TRK 2 · **Stages** · **Track** · **Global** · Run · Reset · *EDIT lane* (Stages page; Shift = back).
Order and Direction moved to the Track page.

**Track page** (for the selected track): Up/Down pick a row (Shift = a page at a time), the jog changes it (Shift = big steps), and
Delete resets it. The rows:
* **ORDER:** play order, direction
* **LEN:** stages, offset, pulses (Auto / 1-64)
* **DIV:** clock div /1-64, pulse count div /1-8
* **SWING:** 50-78 %
* **SLIDE:** amount, type (Analog / Tempo / Acid)
* **GATE:** gate length (1-99 %, Hold), gate scale
* **TRACK (Track Menu):** transpose, slider octaves, slider dir, pulse count (Switch / 1-8), gate type (Switch / Single / …+Rst), gate
  stretching, ratchet mode, rest pitch, global reset, velocity, mute
* **LIM:** positive / negative limit, mode, order, polarity, reset
* **TYPE:** CV type

**Global page:** scale (49 factory, then user 1-1…10-10), root, bottom pitch (Root / C…B), total pulses (-- / 1-1024).

Pads keep editing stages on every page. While you're on a list page, the pads only redraw the playhead.

**Please check:**
* Does every row change what you hear?
  * Swing.
  * Clock div on TRK 2 against TRK 1.
  * LEN pulses (for example 5 against 8 stages).
  * Gate length "Hold", and gate stretching with ratchets.
  * Scale / root / bottom pitch on the notes shown on the Stages page.
* Is the list readable?

---

# Phase 5: MOD lanes and the modulation matrix (build 1.0.4)

Flash `build/PolyendTracker_Polix_1.0.4.ptf`, and copy `sd-card/System/Text/config_hints.txt` to `/System/Text/` again
(it has new help texts). Config > Firmware should show **1.0.4**. Your Polix MIDI settings carry over; the new items start at their defaults.

**Screen buttons have moved:** TRK 1 · TRK 2 · Stages · Track · **MOD** · Global · Run · Reset.
The EDIT lane button is gone: on the Stages page, **Up/Down** pick the EDIT lane (as before), and the header shows it.

**MOD page** (one lane at a time; **Left/Right** pick lane 1-8):
* Top: the lane's 8 stage values (in the destination's units: semitones for Pitch Pre/Post/Offset and Root, octaves, steps of the
  parameter such as "+2" on Stages Len, or volts with no destination; "On"/"--" for gate destinations). The playing stage is orange.
* Below: the lane's settings: Destination, Tracks (TRK 1 / 2 / 1+2), Play order, Direction, Stages, Offset, Pulses, Clock div, CV type, Mute.
  Up/Down pick a row, the jog changes it, Delete resets it.
* Pads, columns 1-8:

| Row | What | Tap | Hold + jog |
|---|---|---|---|
| 1 (top) | stage value | gate lanes: toggle the stage | change the value (Shift = coarse) |
| 2 | ramp (glide from the previous stage's value) | toggle | – |
| 3 | lane select | pick that lane (lit = has a destination) | – |
| 4 | lane mute | toggle (lit = muted) | – |

* Delete with row 1 pads held: clears those stages.

**CTRL 1 / CTRL 2 knobs** (any Polix page): hold **Note** and turn the jog = CTRL 1; hold **Instr** and turn the jog = CTRL 2 (Shift = big steps).
The footer shows both knobs and the three AUX inputs. Defaults are as on the Metropolix: CTRL 1 = Gate Length, CTRL 2 = Slide Amount (both tracks).
* Unipolar parameters (Gate Length, Swing, Stages Len, ...) **set** the value directly: fully CCW = min, fully CW = max.
* "+-" parameters offset the programmed value: noon (64) = no change.
* Accum Dir / Accum Polar have CCW / noon / CW positions.

**Global page** has new rows: CTRL 1 / CTRL 2 (parameter, tracks, knob), AUX X / Y / Z (destination, tracks, amount -100..+100 %),
OUT A / OUT B (output type, source).

**Config > Polix MIDI** has new items:
* **MIDI in port** (default USB + jack).
* **AUX X/Y/Z channel / source / CC or note** — source CC (0 = -5 V, 64 = 0 V, 127 = +5 V), Note gate (that note held = high),
  or Note pitch (1 V/oct from the 0 V note). Channel Off by default.
* **CTRL channel, CTRL 1 CC, CTRL 2 CC** (defaults Off, CC 14, CC 15).
* **OUT A/B channel, CC, gate note** (defaults Off, CC 1, CC 2, no note). Voltages go out as the CC; gates and triggers use the gate note if set, else CC 127/0.

**Please check:**
1. MOD lane → Pitch Pre on TRK 1, a few stages at +7st / +12st: the melody shifts per lane stage. Try Clock div /2 on the lane.
2. MOD lane → Mute or Skip Invert (gate): tap row 1 to set gates; TRK 1 mutes / inverts on those lane stages.
3. Ramp: lane → Pitch Offset with ramps (needs pitch bend on the converter) or lane CC out (MOD lane channel/CC on Config) — CC glides.
4. Lane mute (row 4) stops its effect; Reset restarts lanes with the tracks.
5. CTRL 1 (Note + jog) on Gate Length: gates get longer/shorter. Set CTRL 2 to Octave +-: noon = no change, CW = octaves up.
6. Send CC 14 / 15 on the CTRL channel from a controller: the knobs follow (footer updates).
7. AUX X: channel 1, CC 16, destination Pitch Post on the Global page; move the CC: transposes ±5 oct (amount scales it).
   Try Note gate → Mute, and Note pitch → Root.
8. OUT A: channel e.g. 10, Output = New Stage: a CC 1 = 127/0 blip (or the gate note) on each new stage. Try Run, MOD Clock, Slider 0-5V.
9. Reboot: the Polix MIDI settings are kept. **Note:** the MOD lanes, CTRL and AUX/OUT assignments are part of the Polix preset and
   are not saved yet (Phase 7) — they reset to the demo after a reboot.

Known limits of 1.0.4:
* AUX from MIDI pitch bend isn't supported (the tracker's MIDI drivers don't pass pitch bend in).
* CTRL "BPM (INT)" does nothing yet (the tracker owns the tempo). Accum Reverse (CTRL Accum Dir CCW) is not implemented yet.
* OUT A/B to internal instrument parameters is not done (stretch goal).

---

# Build 1.0.5: Velocity lane

New EDIT lane **Velocity** (Stages page: Up/Down until the header says "Lane: Velocity"; it comes after CV).
* Pad row 4: hold a stage + jog. The first detent from `--` lands on 100, then 1 per detent (Shift = 10), range 1-127.
* Delete clears it back to `--`, which means "use the track's Velocity setting" (Track page: 50 / 75 / 100 / Track CV).
* Brighter pads = louder stages; unlit = `--`.
* CTRL / AUX / MOD lane **Velocity +-** still offsets it, on top of the per-stage value.
* The CV lane is now free for other things (CV→CC, OUT A/B) while each stage keeps its own velocity.

**Please check:** set a few stages to different velocities and watch the note-on velocities in Ableton; set Track Velocity to 50 and
confirm the `--` stages play at 64 and the set ones keep their value.

---

# Build 1.0.6: Phase 6a — Loopy, Stage Player, quick mutes

**Function pads** (top pad row, columns 9-12):

| Pad | What | Light |
|---|---|---|
| col 9 | **LOOPY** | dim = off, mid = Loopy mode, bright = a loop is playing |
| col 10 | mute TRK 1 | bright = muted |
| col 11 | mute TRK 2 | bright = muted |
| col 12 | mute / unmute all MOD lanes | bright = any lane muted |

Mutes switch on the next pulse, as on the Metropolix.

**Loopy mode** (tap LOOPY): the top pad row (stages 1-8) stops editing sliders and becomes the Loopy row, on every page except MOD.
* **Running, 1 finger:** hold a stage. From the next pulse it repeats (LOOP PULSES = Auto), or plays N pulses forward from that stage and wraps.
* **Running, 2 fingers:** hold two stages. It loops linearly between them (left → right, or right → left if the track Direction is Reverse).
  Auto = every looped stage plays all its pulses; with a pulse count it wraps after N pulses.
* **Release:** playback carries on where the sequence would have been.
* **Latch:** tap LOOPY while holding, or leave the Polix screen while holding. With a loop latched, holding new stages replaces it;
  tap LOOPY to unlatch. Tap LOOPY with nothing held or latched to leave Loopy mode.
* **Stopped (Stage Player):** the row lights evenly; press a stage to hear it (pitch, override, velocity, CV). The note lasts as long as you hold it.
* **Global page → LOOPY:** Loop pulses (Auto / 1-64) and Loop target (Current track / TRK 1+2).
* The footer shows "LOOPY 2-5 (latched)" etc.
* MOD-lane / AUX destinations **Loopy** (gate: loop from stage 1 while high), **Loopy Offset** and **Loopy Pulses** now work.

**Please check:**
1. 2 fingers on stages 1 and 4 with all pulse counts at 1: you hear 1 2 3 4 1 2 3 4; with Loop pulses 3: 1 2 3 1 2 3.
2. Release mid-loop: the sequence comes back in time, at the place it would have reached.
3. Latch with LOOPY, go to the Track page: the loop keeps playing. Come back, tap LOOPY: it unlatches.
4. Loop target TRK 1+2 loops both tracks.
5. Stop the transport (or set Run off): pads play stages like a keyboard.
6. Mute pads: mute/unmute on the beat; the Track page Mute row and MOD page mute pads agree.

---

# Build 1.0.7: Phase 6b — randomize / morph / undo, copy / paste

**Function pads row 2** (second pad row, columns 9-11): **RAND · MORPH · UNDO**. They act on the page you're on:

| Page | RAND / MORPH changes |
|---|---|
| Stages | the current EDIT lane of the selected track (all 8 stages). **Hold Shift**: the panel rows instead (pitch sliders, pulse counts, gate types). |
| Track | every setting of the selected track except LEN Pulses and Mute |
| MOD | the selected lane's 8 stage values |
| Global | nothing (the pads are dark) |

* **RAND**: fully random values. Random pitch overrides snap to the scale.
* **MORPH**: small changes. On/off values flip 20 % of the time, small ranges move ±1 20 % of the time, big ranges always move 1-10 %.
  Stages at `--` (no override) stay `--`.
* **UNDO** (lit brighter when there's something to undo): back to how the page was before the first RAND/MORPH. Any hand edit
  (jog, tap, Delete, paste) ends the session, so UNDO won't undo your own edits.

**Copy / paste** with the Tracker's **Copy** button (hold it):
* Press a source pad (it lights up), then press other pads **in the same row** to paste. The row decides what's copied: row 1 slider,
  row 2 pulse count, row 3 gate type, row 4 the EDIT lane.
* MOD page: row 1 copies a stage value (and its ramp), **row 3 copies a whole lane** to another lane.
* **Copy + TRK 1, then TRK 2** (or the other way): on the Stages page copies all the stage lanes; on the Track page all the track
  settings (not the stages or Mute).
* The footer says "COPY: press a source / press targets" while Copy is held.

**Please check:**
1. Stages page, EDIT lane Ratchet: RAND a few times, then UNDO: back to the start.
2. Shift + RAND: new melody and rhythm; MORPH repeatedly: it drifts slowly.
3. Track page RAND: LEN Pulses and Mute stay as they were.
4. Copy: stage 1 slider to stages 3, 5, 7. MOD lane 1 to lane 4. TRK 1 settings to TRK 2.

---

# Build 1.0.8: Accum Reverse

Includes everything in 1.0.6 and 1.0.7. **Accum Reverse** (MOD lane / AUX gate destination, or CTRL **Accum Dir** turned CCW) now works:
while it's high, the accumulated transposition plays mirrored (+3 degrees → −3). When it drops, the pitches go back. The accumulator
itself keeps counting as normal.

**Please check:** TRK 1 stage 1 Accum +1 (Track mode or Stage mode), let it climb a few rounds, then hold a note-gate AUX routed to
Accum Reverse (or turn CTRL Accum Dir fully CCW): the melody drops below where it started by the same amount, and comes back on release.

---

# Build 1.0.9: Phase 7a — presets, autosave, queued loads, Program Change

Copy `sd-card/System/Text/config_hints.txt` to the card again (new hint). Polix creates `/System/Polix/` on the SD card by itself.

**Autosave:** everything you do in Polix (the whole preset plus user settings such as Load delay) is saved to
`/System/Polix/live0.plx` / `live1.plx` about 3 s after you stop changing things, and comes back after a reboot. The first boot
with 1.0.9 still starts from the demo sequence.

**Presets page:** function pad **PRESETS** (second pad row, column 12; it lights while the page is open). Tap it again, or any
page button, to leave.
* The screen shows all 64 slots (8 banks × 8). Bright = saved, dim = empty, blue frame = the preset in use, orange blinking = queued.
* The pads show **4 banks at a time**: pad rows 1-4 = banks 1-4; **Left/Right** switch to banks 5-8 (the bank numbers on the left light up).
* **Tap** a slot: load it (on release). **Shift + tap**: save into it. A used slot asks for a second Shift + tap before overwriting
  (saving over the preset in use doesn't ask). **Hold a slot + Delete**: clear it.
* List rows (Up/Down + jog): **Load delay** (Instant / Queue pulses / Total pulses) and **Queue pulses** (-- / 1-4096, Shift = steps of 16).
  * Instant: loads on the next pulse.
  * Queue pulses N: loads at the next multiple of N pulses since the last reset ("--": only when you press Reset).
  * Total pulses: loads when the playing preset's Total pulses (Global page) comes round; with Total pulses "--" it behaves like Queue pulses.
  * While stopped, every load happens at once. Loading resets the sequence.
  * Tapping the queued slot again (or an empty slot) cancels the queued load. Saving is blocked while a load is queued.
* **MIDI Program Change:** Config > Polix MIDI > **Preset PC channel**. Program 0-63 = slot 1-1 … 8-8 (bank × 8 + slot), following the Load delay.

**Please check:**
1. Save a few presets, change things, load them back. Reboot: the last state is back, and the presets are still there.
2. Queue pulses 16 while playing: a tapped preset blinks, then switches on the next 16-pulse boundary in time.
3. Cancel a queued load by tapping it again.
4. Program Change from Ableton loads presets.
5. Any hiccups in audio or the UI when saving / autosaving while patterns play (SD writes run in the main loop).

---

# Build 1.0.10: Phase 7b — preset chains, user-scale editor

## Chain page: **Shift + PRESETS** pad (Shift + PRESETS again, or PRESETS, to leave)
The list shows the working chain (up to 32 links): link number, preset, repeats (×1-64) and mutes (M1 = TRK 1, M2 = TRK 2, MOD).
The last row is "+ new link". Up/Down select a row.
* **Build a chain (Quick Chain):** with the "+ new link" row selected, tap preset pads (same layout as the Presets page,
  Left/Right = banks 5-8): each tap appends a link; tapping the same preset again right away adds a repeat.
  On an existing link, tapping a preset changes that link's preset.
* **Jog:** repeats of the selected link (Shift = steps of 8).
* **Mute pads** (top row, columns 10-12): the selected link's TRK 1 / TRK 2 / MOD mutes. On the "+ new link" row they set the
  mutes for the next links you add.
* **Insert:** inserts a copy of the selected link. **Delete:** deletes it. **Shift + Delete:** clears the whole chain.
* **CHAIN on/off:** the RAND pad position (second row, column 9) lights while the chain is on.
  * Chain on + Play: link 1 loads, then each link plays its preset's **Total pulses × repeats** (Global page), or Queue pulses ×
    repeats if Total pulses is "--" (if both are "--" the link holds until Reset). Then the next link loads, resetting the
    sequence, with the link's mutes applied. After the last link it loops to link 1.
  * Stop or Reset goes back to link 1. The playing link is shown in orange.
  * While the chain is on, presets are read-only (no load / save / clear) and the chain can't be edited.
* **Chain slots:** the 8 pads in rows 3-4, columns 9-12. Tap = load into the working chain (chain off only), Shift + tap = save
  (a used slot asks for a second Shift + tap), hold + Delete = clear. Bright = saved, brightest = the one loaded.
* The working chain is autosaved (`/System/Polix/chain.plx`); saved chains are in `/System/Polix/Chains/`.

## Scale page: **SCALE** pad (row 3, column 9; again to leave)
* The screen shows a piano with the scale's notes (blue) and root (orange). Rows: Scale, Root, Lock (User mod).
* **Pads rows 2-3 = piano keys** (row 3 white keys C-B on columns 1-7, row 2 black keys above them). Tap toggles a note
  — for **user scales** only. Factory scales are read-only:
* **Copy button:** copies the scale in use (notes + root) into User slot x-y (Left/Right picks it, Shift = jump 10) and
  switches to it, ready to edit.
* **Root** on a user scale edits that scale's own root. **Lock** marks the user scale used as 0 V for Scale (User) modulation.

**Please check:**
1. Make a chain of 3 presets with Total pulses 16 / 32 / 16 and different repeats; turn it on and play: the changes land on time.
2. Link mutes work; Reset jumps back to link 1.
3. Save the chain to slot 1, clear it, load it back. Reboot: the working chain is still there.
4. Scale page: copy Minor Pentatonic to User 1-1, add a note with the pads, and hear it in the sequence.

---

# Build 1.0.11: Phase 8 — MX expander, CLK OUT, Root and CC learn over MIDI

Copy `sd-card/System/Text/config_hints.txt` to the card again. Your Config > Polix MIDI settings carry over; the new items start Off.

New items on **Config > Polix MIDI**:
* **MX channel / MX messages / MX mode / MX track / lane** — the Metropolix MX gate expander as MIDI: 8 gates as notes 35-42 or
  CC 102-109. Modes:
  * Transport A: 1 run, 2 reset, 3 /1, 4 /2, 5 /4, 6 /4 (+2), 7 /8, 8 /16
  * Transport B: 1 run, 2 reset, 3 /1, 4 /3, 5 /4, 6 /5, 7 /8, 8 /16
  * Transport C: 1 run, 2 reset, 3 ×4, 4 ×2, 5 ×1, 6 /2, 7 /4, 8 /8
  * Prob Clocks: 1-4 = ×1 at 100/75/50/25 %, 5-8 = /2 at 100/75/50/25 %
  * Mod Clocks: the 8 MOD lane clocks
  * Stage Num: gate n is high while stage n plays on the chosen track (muted track = no gates)
  * Mod Stage Num: the same for the chosen MOD lane
  * Mod Gate / Mod Trig: gate (or trigger) n from MOD lane n's value; velocity or CC value = the value
  Clocks count Polix pulses (16ths) since the last reset; triggers last one audio block (~3 ms).
* **CLK OUT channel / note / CC / div - 1 / offset** — a trigger every Nth pulse (div - 1 = 0..255 → /1../256), offset pulses later.
  Uses the note if set, otherwise the CC. (The MIDI clock itself still comes from Config > MIDI.)
* **Root channel** — a note-on there sets the root to that note (factory scales only, like the Metropolix).

**CC learn:** while Polix is stopped, editing a MOD lane stage value (or a CV lane value) sends that lane's CC once, so a synth / DAW
can MIDI-learn it.

Not done (on purpose): MIDI clock / transport / SPP from Polix — the tracker already sends them, and a second clock would
double them; SysEx backup — the files on the SD card are the backup.

**Please check:**
1. MX Transport A on a channel to a MIDI monitor: 8 notes at the right rates; Reset sends note 36.
2. MX Stage Num follows TRK 1's stages; Mod Clocks follow the lane clock divs.
3. CLK OUT /4 offset 1: a trigger every quarter note, one 16th late.
4. Root channel: play notes from a keyboard, the sequence transposes (factory scale).
5. CC learn: stopped, MOD lane with a CC: turning a stage value moves the mapped control in Ableton's MIDI learn.
