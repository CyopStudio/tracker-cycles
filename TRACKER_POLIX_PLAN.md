# tracker-polix — Metropolix-style Sequencer for the Polyend Tracker (plan)

> Status: **All phases (1–8) done; build 1.0.11 device-tested and working** (updated 2026-12-15)
> Fork name: **tracker-polix**. Target: **Original Tracker (MK66)** only.
> Base: `polyend/tracker-ce` @ `995918a` (Tracker Community Edition, post-1.0.0)
> Reference: *Intellijel Metropolix Manual, FW 1.6.5, rev. 2026.08.28* (local copy in
> `../reference/metropolix_manual_v1.6.5.pdf` / `.txt`, page numbers below refer to it).
> We keep the manual out of the repo (copyright). Manual page numbers are given as `[p.NN]`.

---

## Where we are (2026-12-15)

* **Branch `tracker-polix/develop`**: Phases 1–8 committed. `tracker-polix/main` = 1.0.5; 1.0.11 has now passed its device test, so main can be fast-forwarded to it. Pushed to `origin` = github.com/CyopStudio/tracker-cycles (shared with the Cycles fork; Polix lives only under `tracker-polix/`).
* **Host tests:** `make test` in `core/polix` → 398 checks, 0 failures. `make check` (layering) passes.
* **Firmware:** `build/PolyendTracker_Polix_1.0.11.ptf`. Flash 984,144 B (93.9%, ~64 KB free);
  Polix costs +44 KB over the CE baseline so far. The lower SRAM bank still has 360 B spare.
* **Confirmed on the device:** Polix MIDI playback (Phase 2), and the Polix screen via Shift+Pattern with Order/Direction
  changes (1.0.2).
* **Device-tested:** 1.0.11 works (2026-12-15), which covers everything in 1.0.6–1.0.10 too. A few minor bugs came up; they are tracked and fixed separately. 1.0.5 was the previous tested build (Phase 4 pages and Phase 5 matrix). Checklists in
  `docs/polix_device_test.md`.
* **MIDI/audio timing (closed 2026-12-01):** not a firmware issue. On-device measurement (CE 603fd11 + a temporary diagnostic):
  the sample note-on and its MIDI note-on happen in the same audio callback; the first loud output sample follows 6.0 ms later
  (+1 graph block), so ~9 ms at the jack. The 30-100 ms offsets seen in Ableton came from an intermittent Win10 sound-card problem.
* **All planned phases (1-8) are implemented.** User manual: `docs/polix_manual.md`. Web version: https://cyopstudio.github.io/tracker-cycles/polix/ (branch `tracker-polix/pages`; rebuild with `python3 docs/manual_site/build.py <pages checkout>` after editing the manual). 1.0.11 is device-tested (2026-12-15). Next: fix the minor bugs found in that test.
* **Image name limit:** `PolyendTracker_Polix_1.0.10.ptf` is exactly 31 characters (the bootloader maximum): patch numbers up to 99 fit; go to 1.1.0 before 1.0.100.

### Branches (D13)
tracker-polix is a permanent fork: it never merges back into Tracker CE. Upstream changes only flow *in*.

| Branch | Role |
|---|---|
| `tracker-polix/develop` | Day-to-day work; every test build (1.0.x) is built from here. |
| `tracker-polix/main` | Stable: only fast-forwarded to a develop commit whose build has passed its device test. |
| `tracker-polix/release/<major.minor>` | Cut from main when we publish a release (e.g. `release/1.0`); release fixes go here and are merged back into develop. Tag each published build `polix-v<ver>`. |
| `main` | **Not Polix.** In this repo `main` belongs to the tracker-cycles (Tidal) fork. Never merge it into `tracker-polix/*`. |

**Upstream CE** comes from Polyend directly, not from this repo's `main`:

```
git remote add upstream https://github.com/polyend/tracker-ce   # once per checkout
git fetch upstream main
git checkout tracker-polix/develop && git merge upstream/main
```

That is the only way CE changes enter Polix: merge `upstream/main` into `tracker-polix/develop`, build, device-test, then fast-forward `tracker-polix/main` as usual.

The CE CI workflows (`.github/workflows`) only trigger on `main`; we'll point them at `tracker-polix/*` once the fork is hosted.

### Builds
The patch number goes up by one for every image handed over for testing (`ORIGINAL_VER_PATCH` in `version.mk`).

| Version | Contents | Device test |
|---|---|---|
| 1.0.0 | Phase 2: firmware hook, MIDI mirror, Config > Polix MIDI | ✅ MIDI playback |
| 1.0.1 | Phase 3: Polix screen (Shift + Pattern) | – |
| 1.0.2 | Order / Direction on screen buttons 7 and 8 | ✅ Order / Direction |
| 1.0.3 | Phase 4: Track and Global pages | ✅ via 1.0.5 |
| 1.0.4 | Phase 5: MOD page, CTRL 1/2, AUX X/Y/Z from MIDI, OUT A/B to MIDI | ✅ velocity via the CV lane |
| 1.0.5 | Velocity EDIT lane (per-stage velocity, separate from CV; D12) | ✅ works (2026-11-30) |
| 1.0.6 | Phase 6a: Loopy (1/2-finger, latch, target, Loopy mod destinations), Stage Player, function pads with quick mutes | ✅ via 1.0.11 |
| 1.0.7 | Phase 6b: RAND / MORPH / UNDO pads, Copy-button copy/paste | ✅ via 1.0.11 |
| 1.0.8 | Accum Reverse (accumulated offset mirrored while high) | ✅ via 1.0.11 |
| 1.0.9 | Phase 7a: presets (64 on SD), Presets page, Load delay / Queue pulses, live-state autosave, MIDI PC → preset | ✅ via 1.0.11 |
| 1.0.10 | Phase 7b: preset chains (Chain page, 8 chain slots), user-scale editor (Scale page) | ✅ via 1.0.11 |
| 1.0.11 | Phase 8: MX expander over MIDI, CLK OUT trigger, MIDI Root channel, CC learn while stopped | ✅ works (2026-12-15); minor bugs to fix separately |
| 1.0.12 | Merged CE v1.1.0 (`upstream/main` 73c63ff): Oxide / sample-slot synths, USB audio hardening, ~2.9 ms lower output latency, SD content version check (copy the new `sd-card/System` incl. `version.txt` 20261215). Flash 986,320 B (94.06%, +1.3 KB); lower SRAM margin 356 B; 398 host checks | pending |

(1.0.0–1.0.3 were all built as "1.0.0"; the numbers were assigned afterwards.)

---

## 0. Goal and scope

Build a fork of the Tracker CE firmware that adds (or is replaced by) a **Metropolix-style
performance sequencer**: 2 pitch/gate "note tracks" that share one 8-stage program, 8 MOD
lanes, the pulse-count/gate-type model, the accumulator, Loopy, presets and chains,
and the modulation matrix (CTRL/AUX/MOD destinations). Everything is played through the Tracker's
internal sample/synth voices and MIDI out.

A Metropolix is a 34HP Eurorack CV/gate module. The Tracker has **no CV/gate jacks**: the
firmware has no CV/DAC output code. So "outputs" have to become internal instruments plus MIDI,
and "inputs" (AUX X/Y/Z, CLK, RESET) have to become MIDI, internal LFOs or other virtual sources.
This means the port is a **re-interpretation of the behaviour, not a hardware clone**. See §5.

### Decisions so far (2026-11-30)
| # | Decision |
|---|---|
| D1 | Name: **tracker-polix**. |
| D2 | Target: **Original Tracker (MK66, Cortex-M4F 180 MHz, 1 MB flash, 256 KB RAM, 16 MB SDRAM)**. Tracker+ and Mini are out of scope. |
| D3 | **Every Metropolix CV/gate input and output is mirrored over MIDI**, so that an external MIDI-to-CV converter can rebuild the modular interface (§5.1). Internal sample voices are an *additional* destination. |
| D4 | UI is decided as we go. Starting idea: **hold a stage pad and turn the jog wheel** to set that stage's "slider" (and the same gesture for other per-stage values). |
| D5 | **The stock tracker sequencer stays, and keeps playing alongside tracker-polix on the same clock** (§5.3). Flash is tight but fits (§4.1). The tracker-cycles strip is only an emergency fallback, since it would contradict this decision. |
| D6 | **All MIDI channels and MIDI-CV settings live on their own page in the Config menu** (`Config > Polix MIDI`), not in the sequencer screens (§5.1.1). |
| D7 | **Generic MIDI-CV mapping**, not tied to any particular converter: every jack is freely assignable (channel, message type, number, range). Converter-specific presets can come later as data (§5.1.2). |
| D8 | **Shift + Pattern opens tracker-polix** (Pattern alone still opens the pattern editor; from the Polix screen, Pattern returns to it). |
| D9 | **Presets are global** (on SD, not saved in tracker projects): 64 presets, 8 chains, 100 user scales, shortcuts, plus the "live state" autosave that stands in for the Metropolix's EEPROM. |
| D10 | **Hook into the sequencer through a thin adapter, so that the sequencer can be removed later** without touching the Polix engine or UI (§5.3.1). |
| D12 | **Per-stage Velocity lane, separate from the CV lane** (an addition to the Metropolix, where per-stage velocity needs Velocity = Track CV). `--` = the track's Velocity setting; 1–127 overrides it for that stage. Velocity modulation (CTRL/AUX/MOD Velocity ±) still offsets it. |
| D13 | **Permanent fork with its own branch namespace** `tracker-polix/` (develop, main, release/&lt;ver&gt;); never merges back into CE. CE updates come from Polyend's CE `main` via the `upstream` remote (https://github.com/polyend/tracker-ce), never from this repo's `main`, which is the tracker-cycles fork (see "Branches"). |
| D11 | **Tracker Play starts both; Polix has its own Run toggle.** With Run off, Polix stays silent while patterns play. Turning Run on while the transport is playing starts Polix on the next step, phase-aligned to the step grid. Turning it off stops Polix on the next step and sends note-offs and gates low. Stop stops both. The toggle is part of the global live state (D9). |

Rename (2026-11-30): repo folder `tracker-polix`, edition name `Polix` (`version.mk`), so the firmware image is
`PolyendTracker_Polix_<ver>.ptf`. The `PolyendTrac` prefix must stay, because the MK66 bootloader only lists files with that
prefix, and the total length must stay ≤31 chars. Upstream CE is the `upstream` git remote (https://github.com/polyend/tracker-ce, branch `main`). The CI workflows in `.github/` still say "Tracker CE";
we'll update them when we decide where the fork is hosted.

---

## 1. Metropolix at a glance

* **One shared 8-stage program, set from the front panel:** 8 PITCH sliders, 8 PULSE COUNT switches (1–8),
  and 8 GATE TYPE switches (Hold / Multi / Single / Rest).
* **TRK 1 and TRK 2:** two independent *interpretations* of that program. Each has its own play order,
  length, clock divider, swing, slide, gate length, track menu, and per-stage lanes
  (slide, skip, pitch override, gate override, ratchet, probability, accumulator, CV).
  Each drives its own pitch (1V/oct) and gate output.
* **8 MOD lanes:** 8 stages each, with their own order, length and clock div. Each lane routes to OUT A/B,
  to an internal parameter on TRK 1, TRK 2 or both, or to MIDI CC.
* **Modulation sources:** 2 CTRL knobs (set a parameter directly), 3 AUX CV inputs with attenuverters
  (offset a parameter), and the 8 MOD lanes (offset a parameter). There are about 37 destinations.
* **Performance:** Loopy (1-/2-finger sub-loops, latching), Stage Player (keyboard mode while stopped),
  mutes, randomize/morph/undo for whatever screen is shown, and shortcuts (hold a function button and press a stage).
* **Storage:** 64 presets (8 banks × 8), queued/quantized preset loads, 8 preset chains
  (up to 32 links, ×1–64 repeats, per-link mutes), 100 user scales, and global settings.
* **I/O:** CLK in/out (out divider /1–256 + offset), RESET in (Reset/Run/Run-C), OUT A/B (assignable),
  the MX expander (8 gates), USB/TRS MIDI (notes, CC, clock, transport, PC, SysEx).

---

## 2. Functional specification (condensed from the manual)

### 2.1 Panel program (shared by both tracks)

| Control | Range / values | Notes |
|---|---|---|
| PITCH slider ×8 [p.21] | continuous; quantized by scale | Per-track: range 1–4 oct, direction normal/inverted, transpose ±60 st. Global: Bottom Pitch (C…B or ROOT; if not in scale, the next in-scale note above). |
| PULSE COUNT ×8 [p.23] | 1–8 | Clock pulses spent on the stage. A track can override it with a fixed 1–8 (Track Menu). |
| GATE TYPE ×8 [p.24] | HOLD, MULTI, SINGLE, REST | HOLD: gate high for every pulse and tied into the next stage. MULTI: a gate per pulse (grouped by Pulse Count Div). SINGLE: a gate on the first pulse only. REST: no gate. Per-track override: Switch / Single / Sngl+Rst / Multi / Multi+Rst / Hold / Hold+Rst ("+Rst" keeps REST stages as rests). |

Presets can override the panel ("Pitch Load" Off/Thru/Jump, "Switch Load" Off/Jump). EXIT long-press does
"Sync to Panel". In the port, the "panel" is a stored data layer, so most of this pickup logic becomes simpler (§5.2).

### 2.2 Track Menu (TRK 1/2) [p.34–37]
Transpose ±60 st · Slider Octaves 1–4 · Slider Dir Normal/Inverted · Pulse Count Switch|1–8 ·
Gate Type (see above) · **Gate Stretching** On/Off · **Ratchets** Multiply/Pulse/Gated (only applies
when stretching is On) · **Rest Pitch** Hold/Update · Global Reset On/Off · Velocity 50/75/100/Track CV ·
MIDI Channel —/1–16 · CV→CC —/0–127 · Slide Toggle CC —/0–127 · Slide Amount CC —/0–127 ·
Slide Amount Toggle/Always · Init Track Defaults.
MOD Lane menu: MIDI Channel, MIDI Mod→CC, Init Lane, Init All Lanes.

### 2.3 Track settings buttons (per track; MOD lanes get ORDER/LEN/DIV only)

* **ORDER [p.70–74]:** Play Order × Direction (Fwd/Rev). There are 21 orders: Linear, Ping Pong (ends repeated),
  Pendulum (ends not repeated), Odd/Even, Jump by 2/3/4/5, Hopscotch, Arp 3 Shift −1, Arp 4 Shift −2,
  Arp 4 Shift −1, Converge, Diverge, Growing, Shrinking, Pedal Point, **Brownian** (50% fwd / 25% stay /
  25% back; never resets), **Shuffle** (random permutation that repeats; re-shuffled on reset or a stage-length change),
  **Quasi Random** (no immediate repeats if more than 2 stages), **Random**. The manual lists the exact sequences for each
  (8 stages, Fwd and Rev). These become unit-test vectors (§6). There are 8 user shortcuts (order+direction).
* **LEN [p.75–76]:** STAGES 1–8 · OFFSET 0–7 (shifts "stage 1"; ALT+turn) · PULSES Auto|1–64.
  With PULSES = N, the track resets after N pulses, even part-way through a stage. With Auto it runs indefinitely
  and resets only on RESET. A skipped stage's pulses do not count.
* **DIV [p.77–78]:** CLOCK DIV /1–64 (shortcuts /1 /2 /3 /4 /6 /8 /16 /32) · PULSE COUNT DIV 1–8
  (MULTI only: how many pulses are grouped into one gate. Example: 5 pulses ÷2 → gates of 2, 2, 1).
* **SWING [p.79]:** 50–78%; delays every second pulse; shortcuts use MPC values plus 78. Not on MOD lanes.
* **SLIDE TIME [p.80–81]:** Amount 0–100 · Type **Analog** (constant time), **Tempo** (scales with tempo,
  constant regardless of interval), **Acid** (constant time; the slide happens at the *start of the next* stage, and the
  slid stage's gate is forced to HOLD).
* **(TRACK) GATE [p.82–84]:** Gate Length 1–99% | Hold (percentage of one pulse or ratchet) · Gate Scale
  (scales the track length *and* the per-stage overrides). Shortcuts 1/15/30/45/60/75/90/Hold.

### 2.4 Per-stage lanes (EDIT + button; TRK 1/2) [p.85–106]

| Lane | Values | Semantics |
|---|---|---|
| SLIDE | on/off | Glide into this stage (Analog/Tempo) or out of it (Acid). |
| SKIP | on/off | The stage does not exist for ordering or length. Can be inverted by modulation (an inversion also resets the track). |
| PITCH | `--` or C0–C5 (in scale) | Overrides the slider. SYNC copies the slider (ALT = all stages). |
| GATE | `--`, Rest, 1–99%, 100% (hold) | Overrides the track gate length. Gate Scale still applies. |
| RATCH | 1–8 | Meaning depends on stretching and the Ratchets mode (§3.3). |
| PROB | 0–100%, target Stage/Pulse | Stage: one roll per stage visit. Pulse: one roll per pulse. A failed roll counts as REST for the accumulator. |
| ACCUM | ±degrees, trigger Stage/Pulse/Ratch | Diatonic accumulating transpose (§3.4). |
| CV | ±5 V (or 0–5 V) + ramp Step/sRamp/pRamp, or Gate Toggle | Per-track extra lane. Goes to OUT A/B, MIDI CC, or velocity. |

Bulk edits on every lane: ALT+turn = all stages; ALT+long-press = reset all; on toggle lanes ALT+turn rotates
the pattern and ALT+push inverts it.

### 2.5 ALT functions (ALT + stage button) [p.107–136]
1. **LOAD:** bank (8 colours) × slot. Load Delay: Instant / Queue Pulses / Total Pulses. A queued load can be
   cancelled. It still loads while stopped.
2. **SAVE:** Save+Exit / Save / Clear; asks before overwriting. Not allowed during chain playback or while a load is queued.
3. **OUT A**, 4. **OUT B:** Ctrl1±/+, Ctrl2±/+, CV, First Pulse, Last Pulse, MOD Clock, Mod, New Stage,
   Reset, Root, Run, Slider 0–5V, Slider (Range), Velocity, Mod Trigs. Plus a source (Trk 1/2 or Lane 1–8).
5. **CLK:** out div /1–256, offset 0…div−1.
6. **MX:** Transport A/B/C, Prob Clocks, Mod Clocks, Stage Num, Mod Stage Num, Mod Gate, Mod Trig
   (8 gate outs; over MIDI as CC 102–109 or notes 35–42 on the MX channel).
7. **LIM (accumulator options):** +Limit 1–28, −Limit 1–28 (scale degrees), Mode Stage/Track,
   Order Wrap/Pendulum/Random/Hold, Polarity Unipolar/Bipolar, Reset Manual/Auto/Aux-Mod.
8. **TYPE:** CV lane type Bipolar± / Unipolar+ / Gate Toggle (also applies to MOD lanes).

### 2.6 MOD lanes [p.137–145]
8 lanes × 8 stages. Each stage holds a voltage (±5 V or unipolar, Step/Ramp) or, when the destination is a
gate, an on/off toggle. Each lane has ORDER, LEN, DIV and a mute. The destination is **MOD PARAM** (list in §2.8)
× **MOD ASSIGN** (TRK 1 / 2 / 1+2), or the lane is picked as the source on OUT A/B. MIDI CC out per lane.
The value display changes with the destination (for example, semitones for Pitch Pre).

### 2.7 CTRL knobs [p.146–153]
Each of the 2 knobs gets a parameter and a track (1/2/1+2). ± parameters return the programmed value at noon.
Tri-state parameters (Accum Dir, Accum Polar) have CCW / noon / CW positions. Unipolar parameters **set** the value
directly, rather than offsetting it the way AUX/MOD do. Defaults: CTRL1 = Gate Length, CTRL2 = Slide Amount.
Knob list: Accum Dir, Accum Mode, Accum Polar, BPM, Clock Div In, Direction±, Gate Length, Gate Scale,
Octave±, Pitch Offset±, Pitch Post±, Pitch Pre±, Play Order, Prob±, Pulse Count±, Pulse Div, Pulses Len,
Ratchet±, Root±, Scale(User)±, Skip Invert±, Slide Amount, Slider Invert±, Slider Range, Stages Len,
Stages Offset, Swing, Trk Out Swap±, Velocity±.

### 2.8 AUX X/Y/Z and MOD destinations [p.154–163]
Continuous inputs span ±5 V across the destination's range. Gate inputs switch above 1.5 V. The AUX
attenuverter scales or inverts the input, and for gate destinations it can be turned by hand to generate a gate.
Gate destinations (⎍): Reset, Accumulate, Accum Reverse, Accum Invert, Accum Mode, Accum Polar, Accum Reset,
Mute, Skip Invert, Slide, Slider Invert, Direction, Trk Out Swap, Loopy.
Continuous destinations: Loopy Pulses, Loopy Offset, Root (1V/oct; wraps beyond ±1 oct), Scale (User) (1 V per scale, wraps
within a bank), Octave (stepped at 1 V), Pitch Offset (post-quantizer, unquantized), Pitch Post (post-quantizer,
chromatic, 1V/oct), Pitch Pre (pre-quantizer, 1V/oct), BPM (internal clock only), Play Order, Clock In Div (/1–64),
Probability, Stages Len, Pulse Count, Stage Offset, Gate Length, Pulse Div, Swing, Gate Scale, Pulses Len,
Slide Amount, Slider Range, Ratchet, Velocity.

### 2.9 Global: transport, clock, scale, setup
* **RUN** (Run/Stop or Run/Pause), **RESET** (synced to the next pulse; hold TRK/MOD to reset only that one). Mutes are
  pulse-quantized; a muted track holds its pitch (a slide still finishes).
* **Clock:** internal 0.1–400 BPM (fine step 0.1, tap tempo, shortcuts 20–160); external with EXT CLOCK DIV
  (/1 /2 /3 /4 /6 /12 /24 /48 as shortcuts); MIDI clock. One pulse = a 16th note by convention.
  Clk/Reset Out: Always/Running. Reset input: Reset/Run/Run-C (threshold 1.5 V).
* **Total Pulses** (—/1–1024, saved per preset): global resync length; also used for queued loads and chains.
* **Queue Pulses** (—/1–4096): a load happens at multiples of N pulses since the last reset.
* **SCALE [p.62–68]:** 35 traditional scales (Major modes, Melodic Minor modes, Harmonic Minor modes, Misc:
  Maj/Min Pentatonic, Whole Tone, Half-Whole / Whole-Half Dim, Minor Blues, Chromatic; World: Bhairav/Arabic,
  Hungarian Minor, Chinese, In-Sen, Kumoi, Pelog, Hirajoshi). The text also mentions "49 factory scales" and
  "149 available" (49 + 100 user). We need a definitive list; see §7.
  14 chord scales: Major, Maj6, Maj7, Maj7#5, Maj7b5, Dom7, Maj9, Minor, Min6, Min7, Min7b5, Dim7, Min9, Min11.
  100 user scales (10 banks × 10) store their own root. Scale lock and browse. 8 Scale+Root shortcuts.
  "Scale (User)" modulation steps through the locked scale's bank.
* **Setup:** Bottom Pitch, Tuner, Run on Boot, Run Btn mode, Encoder Confirm, Show Pos, LED/screen levels,
  CV Out Delay 0–21 ms, MIDI clock out, MIDI transport, MIDI Root Ch, MIDI PC Ch (PC 0–63 → preset), MIDI MX Ch/type,
  SysEx backup, Init Preset (user-definable), Factory menu.

### 2.10 Loopy, Stage Player, mutes [p.39–46]
* **Loopy** (TRK 1/2 only; target Current or 1+2): LOOP PULSES Auto | 1–64. **1-finger:** loop from the held stage
  for N pulses (Auto = repeat that stage). **2-finger:** loop between the two held stages (Fwd: left→right, Rev: right→left).
  N less than the span truncates; N greater than the span wraps. Loopy ignores skips. It starts on the next pulse. When released,
  playback **resumes where it would have been** (the underlying sequence keeps advancing in the background). Latch with
  the LOOPY button again, or by leaving the screen while still holding.
* **Stage Player** (while stopped): a stage button plays that stage's pitch, CV and slide; the gate lasts as long as the button is held.
* **Mutes:** LOOPY + TRK/MOD/lane. Saved with presets.

### 2.11 Presets, chains, copy/paste, randomize
* **Preset content:** every track and stage parameter, the scale, panel values (optionally loaded), CTRL assignments and values
  (optionally loaded), AUX assignments (optionally loaded), Total Pulses, mutes, Loopy settings.
  **Not in a preset:** SETUP, BPM, shortcuts. The full "What's Stored Where" table is at [p.169–171]. It is the
  starting point for our data model (§5.4).
* **Chains [p.171–178]:** up to 32 links (preset, repeats ×1–64, mutes TRK1/TRK2/MOD); a link lasts Total
  Pulses × repeats. Quick Chain entry (hold SETUP). Chain Follow. 8 chain slots. While a chain plays, presets are read-only.
* **Copy/Paste [p.164–165]:** stage→stage (within a lane), track settings page TRK→TRK, track menu,
  MOD lane→lane, scale→user slot.
* **Randomize [p.179]** (ALT + AUX buttons, applied to the current screen): X = full random (but never LEN Pulses);
  Y = morph (toggles: 20% chance to flip; fewer than 10 options: 20% chance of ±1; otherwise ±1 up to ±10% of the range);
  Z = undo back to the state when ALT mode was entered.

### 2.12 MIDI [p.180–186]
Per track: channel, notes with velocity (static or from the CV lane), CV→CC, slide toggle CC, slide amount CC.
Per MOD lane: channel and CC. Clock in/out, transport (SPP=0 on reset), Root via note-on, PC→preset,
MX→CC 102–109 or notes 35–42, SysEx backup and restore. While stopped, adjusting a CC-mapped value sends
a single CC (for MIDI learn).

---

## 3. Engine semantics we must reproduce exactly (and open ambiguities)

### 3.1 Clock and pulse hierarchy [p.168]
Global clock pulse (a 16th note) → per-track/lane **CLOCK DIV** → track pulses → stage **PULSE COUNT**
→ (MULTI) **PULSE COUNT DIV** grouping → **ratchets** subdivide within the gate window. Swing delays every
second *track* pulse. Gate resolution is described as "1 tick = 1/96 of a clock pulse" [p.167]. Gates are
truncated 1 tick before the stage boundary.

**Tracker mapping:** the Tracker sequencer runs `kTicksInStep = 576` ticks per 16th (48 µSteps × 12
nanoSteps) on a fixed-point internal clock (`core/source/internalTickClock.h`). 576 = 6 × 96, so the
Metropolix 96-tick gate grid maps exactly. Ratchet counts 5 and 7 do not divide 576, so we will need
fractional accumulation or rounding (decision in Phase 1).

### 3.2 Gate length
* Stretching **Off:** length = % of one pulse, or of one ratchet slot.
* Stretching **On:** length = % of the *note* (the whole stage for SINGLE/HOLD; the pulse-group for MULTI).
* The effective % is (stage override or track length) × Gate Scale, then modulation. HOLD/100% ties into the next stage.
* Acid slide forces the stage to HOLD.

### 3.3 Ratchets [p.93–97]
* Stretching Off: each pulse window is divided into *x* equal gates.
* Stretching On + **Multiply:** *x* ratchets spread across the whole note (pulse count, or the MULTI group).
* Stretching On + **Pulse:** *x* ratchets inside the first pulse (classic).
* Stretching On + **Gated:** the rate is *x* per pulse, and the ratchets continue while the stretched gate is high.
  The count varies with gate length.
* The manual explains several cases only in diagrams that pdftotext lost [p.94–97]. **TODO:** render those
  pages to images and transcribe them into test cases.

### 3.4 Accumulator [p.100–102, 126–134, 157–158]
* The amount is in **scale degrees** (diatonic). The trigger is Stage / Pulse / Ratch, filtered by gate type
  (table at [p.102]): with REST or a failed probability roll there is no accumulation; SINGLE accumulates only on the first pulse;
  HOLD accumulates once per stage visit for every trigger type.
* **Mode Stage:** a per-stage counter. **Mode Track:** each stage's amount is added to a shared track offset
  that every stage uses (the C D E F → D E F G example).
* **Limits:** +1…+28, −1…−28 degrees. Order **Wrap** (Unipolar: back to 0; Bipolar: to the opposite limit),
  **Pendulum** (bounces between the limit and 0, or between the two limits), **Random** (drunk walk: 50% in direction, 30% opposite, 20%
  stay; step size 1…|amount|), **Hold** (stays at the limit until reset).
* **Reset:** Manual (RESET, or Run/Stop), Auto (whenever the sequence resets, including on PULSES length), Aux/Mod only.
* **Modulators:** Accumulate (gate = allow), Reverse (**decided**: the accumulated offset plays negated while high, + ↔ −),
  Invert (flip the amount's sign), Mode toggle, Polar toggle, Reset trigger; CTRL Accum Dir is tri-state (fwd / freeze / reverse).
* **Ambiguities:** the default amount ("±7 default" vs. a reset value of 0);
  whether wrap lands exactly on the limit or uses modulo arithmetic. The worked examples exist only as diagrams
  [p.128–133]. We need to transcribe them, and ideally check against real hardware.

### 3.5 Pitch pipeline (inferred order — verify)
```
slider (0..1) ─┬─ Slider Dir/Invert ─ Slider Range (1–4 oct, +Slider Range mod) ─ Bottom Pitch
               └─ or PITCH override (absolute note)
→ + Pitch Pre (scale degrees / 1V-oct pre-quant)  + Accumulator (scale degrees)
→ QUANTIZE (scale, root, + Root mod, Scale(User) mod)
→ + Transpose (±60 st) + Octave mod + Pitch Post (chromatic)
→ + Pitch Offset (unquantized → MIDI pitch-bend / fine tune)
→ Slide (Analog / Tempo / Acid) → voice / MIDI note
REST stage: Rest Pitch = Hold (keep the previous pitch) | Update.
```

### 3.6 Reset and sync rules
Global RESET: all tracks with Global Reset = On, plus all lanes; synced to the next pulse; resets accumulators (when Reset = Auto
or Manual) and fires the First-Pulse/Reset outputs. Total Pulses forces a global resync. Brownian, Random and Quasi
Random never reset by themselves. Shuffle re-rolls on every reset. Skip Invert resets the track.

---

## 4. Tracker CE platform facts relevant to the port

| Area | Fact | Where |
|---|---|---|
| Devices | Original Tracker (MK66, M4F 180 MHz, 16 MB SDRAM), Tracker+ (i.MX RT, M7 600 MHz, 64 MB), Tracker Mini (i.MX, **no pad grid**: D-pad and handheld controls) | `README.md`, `docs/developer_guide.md` §5 |
| Build flags | `PLATFORM_IMX`, `TRACKER_MINI`, `FEATURE_SYNTH`, `GUI_HANDLE_SYNTH`; `CUSTOM_DEFINES=` | `core/makefile`, dev guide §5 |
| Controls | 48 RGB pads (12×4), jog wheel/encoder, ~44 buttons (Play, Rec, Copy, Insert, Delete, Shift, arrows, 5 screen fn keys, ±1/±10…) | `core/interface/core/interfaceDefs.h`, `core/source/mtPadBoard.*`, `mtPadsBacklight.*` |
| Display | FT812 graphics controller, theme and font system | `core/libs/NewDisplay`, `ThemeManager` |
| UI framework | `Interface::modules[]` screen modules (fixed indices; do not shift them) | `core/interface/core/interface.cpp` |
| Sequencer | `Sequencer` class: 16 tracks (8 sample + 8 MIDI/synth), 128-step patterns, step = note/instr/2 FX/volume/micromove; `kTicksInStep = 576`; play modes Fwd/Back/Random/Custom1–20/PingPong; swing; song mode | `core/source/mtSequencer.{h,cpp}`, `mtSequencer_patternEdit.cpp`, `core/AudioEngine/mtAudioSequencer.cpp` |
| Clock | Fixed-point Q38.26 internal tick clock, advanced per audio block; external MIDI clock at 24 ppqn with tempo estimation | `core/source/internalTickClock.h`, `Sequencer::handleMidiInClock` |
| MIDI | USB and TRS jack: notes, CC, PC, pitch bend, aftertouch, clock, transport, SPP | `core/source/mtMidi.{h,cpp}` |
| Scales | 39 scale bitmasks (+ root) used by pads/keyboard | `core/source/scales.{h,cpp}` |
| Voices | Sample instruments (48 slots), PolySynth `.psyn` engines on IMX (CHIP, DIRT, …), internal synth arp/step `SequencerEngine` | `core/AudioEngine`, `synth/` |
| Storage | SD card projects (`.mtp` patterns v6, `.pti` instruments), `ConfigManager`, workspace autosave | `core/FileManager`, `core/include/ConfigManager.h` |
| CV/Gate | **None in firmware.** | grep: no CV/DAC output paths |
| Licence | MIT, plus a "no wholesale commercial clone" restriction (Part 2) and proprietary prebuilt `.psyn` engines (Part 3) | `LICENSE` |

### 4.1 MK66 budget — measured 2026-11-30 (`make original`, CE @ `995918a`, GCC 10.3)

| Region | Used | Size | Free |
|---|---:|---:|---:|
| FLASH | 912,236 B (87.0%) | 1 MB | **~133 KB** |
| RAM (internal, heap + stack come out of the free part) | 180,860 B (69.0%) | 256 KB | ~81 KB |
| EXTERNAL_RAM (SDRAM) | 15,686,400 B (93.5%) | 16 MB | ~1.0 MB |

Object `.text` sizes of the stock sequencer and its editors (from `.o` files before gc-sections, so these are upper bounds):
`mtSequencer*` 42.4 KB · `mtAudioSequencer` 16.2 KB · `patternEditor` 46.9 KB · `songEditor` 12.0 KB ·
`performanceMode` + `mtAudioPerformanceMode` 20.5 KB · `sampleRecorder` 27.2 KB · `Exporter` 4.8 KB.
In tracker-cycles, the full strip (sequencer, pattern/song editors, performance mode, recorder, export) measured
**−167 KB** (857,684 → 690,784 B). Other cheap wins measured there: verbose C++ demangler **−32 KB**,
MOD/IT import/export **−15 KB**.

**Estimated tracker-polix footprint (to verify per phase):**
engine 20–30 KB · UI screens 40–70 KB · presets/chains/scales 10–15 KB · MIDI mirroring 5–10 KB
→ **~75–125 KB**. Data is small: one preset is ~2–4 KB, the runtime state under 4 KB of internal RAM, and the
64 presets, 8 chains and 100 user scales live on SD / in SDRAM.

**Verdict:** it fits beside the stock sequencer, but only just (roughly 10–55 KB margin). The two cheap wins above give
~47 KB more without touching the sequencer. The plan:
1. Build alongside the sequencer (option A). Track flash in every phase (`arm-none-eabi-size -A`).
2. If we pass ~95% flash, take the demangler and MOD/IT wins first.
3. If that is still not enough, cut other optional features first: for example the sample recorder (27 KB of objects), the file viewer, or the
   ANSI renderer. The tracker-cycles strip (removing the sequencer) is off the table, because the sequencer must keep playing (D5).
The engine is portable C++ with no dependency on `Sequencer`, so switching to the strip later costs only the integration layer.
CPU is not a concern: the Metropolix logic is tiny next to the sample engine.

---

## 5. Mapping Metropolix → Tracker (first proposal)

### 5.1 I/O mirrored over MIDI (D3) — "MIDI-to-CV converter" model

Every Metropolix jack becomes a MIDI message, so that any MIDI-to-CV interface can rebuild the modular setup.
Each jack gets a **channel and message assignment** on the Config page below (D6), with generic defaults (D7):

| Metropolix jack | MIDI out (default proposal) | Converter rebuilds |
|---|---|---|
| TRK 1 PITCH + GATE | Note on/off on ch 1. Pitch = note number. Pitch Offset / fine pitch via **pitch-bend** (agreed bend range, e.g. ±2 st) | 1V/oct + gate |
| TRK 2 PITCH + GATE | same, ch 2 | |
| Slides | Analog/Tempo: **pitch-bend ramp** from the old note to the new one (legato note), *or* Slide Toggle CC 65 + Slide Amount CC 5 (as on the Metropolix). This is a per-track choice. Acid = legato overlap (gate held) + glide. | portamento |
| Velocity | Note velocity (+ an optional velocity CC) | velocity CV |
| OUT A / OUT B | CC (default CC 1 / CC 2 on a "CV" channel). ±5 V maps to 0–127 with 64 = 0 V; unipolar maps 0–5 V to 0–127. Optional 14-bit CC (MSB/LSB) for smoother CV. Gate/trigger types → note on/off or CC 0/127. | CV/gate outs |
| CLK OUT | MIDI clock (24 ppqn) plus an optional "clock trigger" note at the CLK OUT div/offset | clock out |
| Reset / First / Last Pulse, Run | Start/Stop/SPP=0, and/or trigger notes | reset/run gates |
| MX gates 1–8 | Notes 35–42 or CC 102–109 on the MX channel (same as the Metropolix) | 8 gates |
| CV lanes and MOD lanes → MIDI | CV→CC per track, Mod→CC per lane (same as the Metropolix) | |

| Metropolix input | MIDI in |
|---|---|
| CLK IN | MIDI clock (Clock Src = MIDI). EXT CLOCK DIV applies to the 24 ppqn clock (/6 = 16ths). |
| RESET IN (Reset / Run / Run-C) | Start / Stop / Continue / SPP=0, or a chosen note (gate = note held) |
| AUX X / Y / Z | One CC each (channel + CC number), or pitch-bend, or a note (gate destinations: note held = high; continuous: note number = 1V/oct). The attenuverter becomes a stored ±100% amount. |
| CTRL 1 / 2 | Jog wheel with a modifier, and also a MIDI CC each |
| Root via MIDI, PC→preset | same as the Metropolix (MIDI Root Ch, MIDI PC Ch) |

Constraints to design for:
* **DIN bandwidth** is ~1000 three-byte messages per second, shared. CC streams from ramps (sRamp/pRamp, MOD lanes) need rate
  limiting and change-only sending, with priority given to notes and clock. USB has far more headroom.
* **Pitch accuracy:** quantized notes are exact. Unquantized Pitch Offset and Analog slides depend on the converter's bend range,
  so this is a global setting.
* **Latency:** the setting CV Out Delay 0–21 ms becomes "MIDI/voice alignment" (delaying the internal voices to match external gear).

Internal sound stays available: each note track can also (or instead) play a Tracker instrument, with Trk Out Swap
swapping the targets. OUT A/B and the MOD lanes can also target internal instrument parameters (stretch goal).

#### 5.1.1 `Config > Polix MIDI` page (D6)
The Config menu is table-driven: `cMenuGroup` / `cMenuItem` entries in
`core/interface/configEditor/configMenu.cpp` point at fields in `mtConfig`, and the existing `MIDI` group is built the same
way. We add a new `cMenuGroup menuPolixMidi(menuBase, "Polix MIDI")` with sub-groups, all stored in a new
`mtConfig.polix` block (global, not per preset, as on the Metropolix). The config file version needs bumping, with
defaults for old files.

| Sub-group | Items |
|---|---|
| **Ports** | Output port: USB / Jack / USB+Jack · Input port: USB / Jack / USB+Jack |
| **Tracks** | TRK 1 / TRK 2: channel (—/1–16) · CV→CC (—/0–127) · Slide mode (Pitch-bend ramp / Slide CCs / Off) · Slide Toggle CC · Slide Amount CC · Slide Amount Toggle/Always · Velocity CC (—/0–127) |
| **Pitch** | Pitch-bend range (±1…±24 st; must match the converter) · Fine pitch (Off / Pitch-bend) · Note range clamp (low/high note) |
| **Outputs** | OUT A, OUT B, CLK OUT, Reset/Run out: each gets channel · message type (CC / 14-bit CC / Note gate / Pitch-bend / Clock) · number · range mapping (bipolar 64 = 0 V / unipolar). CLK OUT is also as a note trigger. |
| **MOD lanes** | Lane 1–8: channel · CC (—/0–127) · resolution 7/14-bit |
| **MX gates** | Channel · type Note/CC · base note (default 35) / base CC (default 102) |
| **Inputs** | AUX X/Y/Z: channel · source (CC n / Pitch-bend / Note gate / Note pitch) · amount ±100% (the attenuverter) · RESET-in source (Transport / Note n) · CTRL 1/2 CC |
| **Control** | MIDI Root Ch · MIDI PC Ch (→ Polix preset) · CC output rate limit (Hz) · Send-on-change only (On) |

Clock in/out and transport keep using the **existing** `Config > MIDI` items, because there is only one clock (§5.3).

#### 5.1.2 Generic mapping (D7)
* There are no device-specific assumptions. All defaults are plain: notes on ch 1/2, CC 1/2 for OUT A/B, CC 20–27 for the MOD lanes,
  MX notes 35–42, bend range ±2 st. The user sets the converter to match, or edits the page.
* Value scaling is defined in "volts" internally (−5…+5 V, or 0…5 V for unipolar, as on the Metropolix), then mapped to 7- or 14-bit MIDI by the
  per-output range setting. If a converter needs different scaling, only that mapping changes.
* Later: "converter profiles" as small text/JSON files on SD (`/System/Polix/Converters/*.json`) that fill in the page. No code changes are needed
  to support a new converter.

### 5.2 Panel → pads, encoder, screen (Tracker / Tracker+; Mini TBD)
* **48 pads = 12 × 4.** Proposal: columns 1–8 = stages. Rows (default "Panel" view):
  row 1 = select stage / pitch edit, row 2 = pulse count (tap to cycle, or hold + jog), row 3 = gate type,
  row 4 = the current EDIT lane toggle or value (slide/skip/…). Columns 9–12 = function keys
  (TRK1, TRK2, MOD, EDIT, ALT, LOOPY, RUN, RESET…). Pad colours copy the Metropolix colour code
  (slide red, skip orange, pitch yellow, gate green, ratch cyan, prob blue, accum magenta, CV pink).
* **Pitch sliders → hold the stage pad + turn the jog wheel (D4).** The "slider" becomes a stored value per stage.
  The jog moves it continuously (like a slider), and the screen shows the keyboard/note as on the Metropolix.
  Holding several pads and turning moves all of them (a "grab a handful of sliders" gesture). The same hold+jog gesture
  can edit whichever lane is active (pulse count, gate %, ratchets, probability…). Because there are no physical sliders, Pitch Load / Switch Load / Sync-to-Panel
  pickup modes mostly collapse to "always stored". We keep the "panel layer vs preset layer" distinction only if it
  is useful for performance (to decide).
* **CTRL 1/2 → jog wheel** (with a modifier) and/or MIDI CC in (map 2 incoming CCs as CTRL knobs).
* **AUX X/Y/Z → virtual inputs:** sources such as incoming MIDI CC / pitch-bend / notes, internal LFOs, the other
  track's CV lane, or an audio-input envelope follower (stretch goal). Each has an attenuverter value.
* **Screens** reuse the Tracker's FT812 UI framework. The fn keys map to the Metropolix buttons
  (ORDER, LEN, DIV, SWING, SLIDE, GATE, SETUP, BPM, SCALE).

### 5.3 Integration: runs beside the tracker sequencer, same clock (D5)

* **One clock:** the tracker's tempo, internal/external clock and MIDI clock in/out drive both. One Polix
  pulse = one tracker step (a 16th = `kTicksInStep` = 576 ticks). Polix is called from the same tick path, so it is
  sample-block accurate with the patterns. The Metropolix's own Clock Src / MIDI Clock Out / Transport / BPM settings
  map onto the tracker's existing ones (there is no second clock).
* **Transport:** Play starts both. Polix RESET/RUN map to tracker Play/Stop plus Polix-only actions
  (reset Polix only, mute Polix). The phase is aligned so that Polix pulse 0 lands on the pattern start.
  Option: re-sync Polix on each pattern start or song position change (setting).
* **Swing:** each Polix track has its own swing (50–78%) applied to its own pulses, independent of the tracker's swing.
* **MIDI collisions:** Polix and the tracker's MIDI tracks can address the same channel. Show a warning on the
  Polix MIDI page; there is no hard lock.
* **CPU and flash:** both engines run, so budget accordingly (§4.1). The Polix engine tick must stay tiny, with no
  allocation in the audio path.

#### 5.3.1 Removable hook (D10)

How the tracker clock works today (`core/source/mtSequencer.cpp`, `Sequencer::tick`): `TrackerImpl`'s audio callback
(`core/source/Tracker.cpp:204`) calls `sequencer.tick(blockSeconds)` once per audio block. With the internal clock, an
`InternalTickClock` emits 576 ticks per step at `getCurrentTempo()`, **with the tracker's swing folded into the tick period**. With an
external clock, each MIDI clock pulse (`receiveClock` in `mtMidi.cpp` → `handleMidiInClock`) plays 24 ticks.

The design: **Polix shares the clock *source* but owns its own tick counter.** Nothing calls into Polix from inside `Sequencer`.

```
Tracker.cpp audio callback ──► sequencer.tick(dt)            (unchanged)
                          └──► polixAudioTick(dt)            ◄── hook 1 (one line)
mtMidi.cpp receiveClock/Start/Stop/SPP ─► polixMidiClockIn() ◄── hook 2 (MIDI layer, not Sequencer)
interface.cpp: Shift+Pattern ─► Polix module (slot 14)       ◄── hook 3 (UI)

core/polix/
  engine/   portable: PolixEngine, PolixClock (own InternalTickClock, no tracker swing,
            own per-track swing), orders, accumulator, gates, presets model.
            No tracker headers. Unit-tested on the host.
  io/       PolixMidiOut → mtMidi send* functions (jack-map from mtConfig.polix);
            optional PolixVoiceOut → instrument note-on (not via Sequencer).
  host/     PolixTransport interface { running(), tempo(), internalClock(),
            onStart/onStop/onLocate events }
            └─ SequencerTransport.cpp  ← the ONLY file that includes mtSequencer.h:
               polls sequencer.getSeqState() / getCurrentTempo() / isSetInternalClock()
               each block and turns edges into start/stop/locate events.
  ui/       Polix module, Config > Polix MIDI page.
```

Rules that keep removal cheap:
1. `#include "mtSequencer.h"` is allowed **only** in `core/polix/host/SequencerTransport.cpp`. We can enforce this with a grep check in the build.
2. **No edits inside `mtSequencer*.cpp` / `mtAudioSequencer.cpp`.** Hooks live only in `Tracker.cpp`, `mtMidi.cpp` and `interface.cpp`,
   and all of those survive the tracker-cycles strip.
3. Polix runs its **own** `InternalTickClock` from the same inputs (block length + tempo, or the same MIDI pulses), so the tracker's swing
   never leaks into Polix. The phase is re-aligned on every transport start/locate, so the two stay locked to the same step grid
   (tracker swing only shifts its odd steps).
4. Polix sends MIDI and internal notes through `mtMidi` and the audio engine directly, never through `Sequencer::sendNoteOn`.
5. Polix state and presets are global SD files (D9), never part of the pattern/project files.

**Removing the sequencer later = swapping one file:** replace `SequencerTransport` with `StandaloneTransport`
(Polix's own Play/Stop/BPM, plus MIDI clock out driven by `PolixClock`, the same way tracker-cycles drives clock out from its
scheduler). Engine, UI, MIDI mapping and presets are unchanged. Polix MIDI clock out stays **off** while the tracker
sequencer exists, because the sequencer already sends it.

**UI hook detail (D8):** the module table (`Interface::modules[]`, `core/interface/core/interface.cpp`) now has 14 entries
(0–13; slot 11 is `globalFileBrowser`, so `docs/developer_guide.md` is out of date on this). Polix is appended as **slot 14**, so no indices shift.
Most modules bind Pattern to `functSwitchModule` → `Interface::switchModuleByButton`, so one Shift check there covers them.
The pattern editor binds its own `functPattern`, the file browser has `gfbSwitchModule`, and the file manager has `fmSwitchModule`; each needs the same check.
Shift+Pattern appears unused today (no Shift branch in `functPattern`); we need to verify this on the device.

#### Options considered
* **A. New "Metro" mode module next to the tracker:** a new `Interface` module and a `MetroEngine` ticked from
  the same clock as `Sequencer`, sending notes through the existing note-on paths (sample voices, synth, MIDI). The tracker,
  song mode, sample editor and so on stay usable. This is the **recommended** option: smallest blast radius, and the work can be split into PRs.
* **B. Metro engine *as* a pattern source:** render Metropolix output into tracker patterns. That is simpler for
  storage, but it loses real-time generative behaviour (probability, Brownian order, accumulator), so we reject it.
* **C. Replace the tracker UI entirely:** the most faithful option, but it throws away the instrument and sample tooling.

### 5.4 Data model (draft)
`MetroPreset` (≈ a few KB; 64 per project or a global bank on SD as `/Metro/Presets/*.mpx`):
panel (pitch[8], pulses[8], gateType[8]) · 2× `MetroTrack` (track settings + track menu + 8× `MetroStage`
{slide, skip, pitchOverride, gateOverride, ratchet, prob, probTarget, accumAmt, accumTrig, cv, cvRamp}
+ accumulator options + CV type) · 8× `MetroModLane` {dest, assign, order, dir, stages, offset, pulses, div,
cvType, midiCh, cc, mute, 8× {value, ramp}} · OUT A/B, MX, CTRL ×2, AUX ×3 assignments · scale and root · Total Pulses
· mutes · Loopy settings. Global: setup, user scales (100), shortcuts, chains (8×32 links).
We store it as a versioned binary with a CRC, like the existing `.mtp`/`.pti` files.

---

## 6. Phased roadmap (seed)

| Phase | Deliverable | Notes |
|---|---|---|
| **0. Groundwork** | Fork and branch; ✅ OG build works (`make original TOOLCHAIN=/home/cyop/toolchains/gcc-arm-none-eabi-10.3-2021.10/bin/arm-none-eabi-`); read `mtSequencer.cpp` tick and note paths; reuse the tracker-cycles lessons (host test harness, `__NOINIT(EXTERNAL_RAM)` rules, the MIDI clock-out offset approach); render the manual's diagram pages to PNG and transcribe them as test vectors. | Baseline flash 912,236 B. |
| **1. Headless engine core** ✅ | `core/polix/engine` + `make test` / `make arm` in `core/polix/`: all 21 orders; track stepping (LEN stages/offset/pulses, skips, pulse counts, clock div); swing; probability (Stage/Pulse); gates (types, Gate Type source, pulse div, gate %, Gate Scale, stretching, 3 ratchet modes, ties); accumulator (orders, polarities, Stage/Track modes, Stage/Pulse/Ratchet triggers, reset modes, Accumulate/Invert/Mode/Polar gates); 49 factory + 100 user scales, quantizer, pitch pipeline, slides (Analog/Tempo/Acid), Rest Pitch; CV lanes (Bipolar/Unipolar/Gate, Step/sRamp/pRamp); 8 MOD lanes; AUX/MOD modulation of 38 destinations; Total Pulses, resets synced to the pulse; tick clock (internal + MIDI). Deferred to later phases: Loopy/Stage Player (6), Accum Reverse, Loopy destinations, BPM modulation (host). | 162 checks pass. MK66 -Os: 11.3 KB flash; `Engine` ≈ 3.6 KB RAM, `Preset` 544 B. Assumptions listed in `docs/polix_test_vectors.md`. |
| **2. Hook into firmware** ✅ (device-tested) | Done:<br>• `core/polix/host`: `polix_host.cpp` owns the engine, the demo preset and the MIDI out, and runs them from the audio callback (`polixAudioTick` right after `sequencer.tick`, `Tracker.cpp`). Polix Run starts and stops on a step (D11).<br>• `SequencerTransport.cpp` is the only file that includes `mtSequencer.h`. `make check` enforces this.<br>• MIDI clock in comes through `receiveClock` in `mtMidi.cpp`.<br>• `core/polix/io/polix_midi_out`: notes, legato, pitch-bend slides and Pitch Offset, slide toggle CC, rate-limited CV-lane and MOD-lane CCs.<br>• `mtConfig.polix` (EEPROM, size-prefixed block) and **Config > Polix MIDI** (29 items).<br>• Fixed a stock bug: number lists with min > 0 opened at the wrong row.<br>• Test steps: `docs/polix_device_test.md`. | Flash 912,236 → 933,012 B (+20.8 KB). RAM +5.8 KB. 177 host checks pass. **Gotcha:** the MK66 lower SRAM bank (`.data` + platform `.bss`) has only ~360 B left below 0x20000000. Never add initialized globals to Polix: use zero-initialized storage + placement new (as `polix_host.cpp` does). |
| **3. Minimal UI** ✅ first cut (device-tested) | `core/polix/ui/polix_screen` (Interface::modules[14]). Shift+Pattern goes through `Interface::switchModuleByButton` and the pattern editor's `functPattern`. The screen shows 2 tracks × 8 stage boxes (note, pulse count/gate type, EDIT lane value, playhead, selection, skip, LEN). Pads: row 1 slider, row 2 pulse count, row 3 gate type, row 4 EDIT lane; tap and hold+jog gestures; jog alone; Shift = coarse; Delete clears; Play; screen buttons for track, lane, Run, Reset. The editing rules are portable and host-tested in `core/polix/edit` (`polix_edit`). | Flash 940,480 B (+7.5 KB). 207 host checks pass. Lower SRAM margin still 360 B. Steps: `docs/polix_device_test.md`. |
| **4. Track settings and menus** ✅ (device-tested) | The Polix screen has three pages: Stages / Track / Global. The Track page is a 30-row list: ORDER, LEN, DIV, SWING, SLIDE, GATE, the Track Menu, LIM and TYPE. The Global page has Scale (49 factory + 100 user), Root, Bottom pitch and Total pulses. Up/Down pick a row, the jog changes it (Shift = coarse), Delete resets it. The rules are portable and host-tested in `core/polix/edit/polix_params`. Deferred: Metropolix stage-button shortcuts (hold ORDER/LEN/... + stage), copy/paste of track settings and track menu (Phase 6), and encoder-confirm (the Tracker applies jog changes at once). | Flash 945,032 B (+4.0 KB). 242 host checks pass. |
| **5. MOD lanes and the modulation matrix** ✅ (device-tested; build 1.0.4) | **MOD page** (screen button 5): one lane's 8 stage values, shown in the destination's units (`edit/polix_modedit`), plus its settings (destination, tracks, order, direction, LEN, DIV, TYPE, mute). Pads: values, ramps, lane select, lane mutes.<br>**CTRL 1/2** (`engine/polix_ctrl`): all 30 Metropolix knob parameters. Unipolar ones set the preset value (`applyCtrl`); ± ones offset it via the mod bus; Accum Dir/Polar are tri-state. Turned by Note/Instr + jog, or by MIDI CC.<br>**AUX X/Y/Z**: routing, tracks and attenuverter are in the preset; the input comes from MIDI CC, note gate or note pitch (`polixMidiIn`, hooked into the note and CC handlers in `mtMidi.cpp`).<br>**OUT A/B**: all 17 output types to MIDI (CC for voltages; note or CC 127/0 for gates and 1-block triggers), honouring Trk Out Swap. New engine trigger `LaneClock` for MOD Clock.<br>`mtConfig.polix` layout 2 (+19 items on Config > Polix MIDI); layout-1 settings are migrated. Screen buttons are now TRK 1, TRK 2, Stages, Track, MOD, Global, Run, Reset (EDIT lane = Up/Down). Not done: AUX from pitch bend (the MIDI drivers drop it), CTRL BPM, Accum Reverse (phase 6), OUT A/B → internal instrument parameters (stretch). | Flash 956,192 B (+11.2 KB). 293 host checks pass. Lower SRAM margin still 360 B. |
| **6. Performance** ✅ (builds 1.0.6 + 1.0.7, device-tested via 1.0.11) | **6a:** Loopy in the engine (`Engine::setLoopy` / `loopyStep`): the track player keeps advancing in the background and its pulse events are replaced by the sub-loop (skips ignored; pulse counts, CLOCK DIV and swing kept; resume where the sequence would be). Manual examples p.41-43 are host tests. 1-finger with LOOP PULSES walks forward from the held stage. Loopy / Loopy Offset / Loopy Pulses destinations. Stage Player (`Engine::audition`, queued to the audio tick). UI: function pads in pad row 1, columns 9-12 (LOOPY, mute TRK 1/2, mute MOD); Loopy mode turns pad row 1 into the loop / Stage Player row; latch by LOOPY-while-holding or leaving the screen. Global page: LOOPY Loop pulses / Loop target.<br>**6b** (`edit/polix_perform`): randomize / morph (manual p.179 rules) / undo per page scope (Stages: EDIT lane, Shift = panel; Track: settings except LEN Pulses and Mute; MOD: lane values), on function pads row 2 (RAND, MORPH, UNDO). Undo = state before the first RAND/MORPH; a hand edit ends the session. Copy/paste with the Tracker's Copy button: source pad then targets in the same row (MOD row 3 = whole lanes); Copy + TRK 1/2 copies stage lanes (Stages page) or settings (Track page). Accum Reverse (1.0.8): the accumulated offset plays negated while the gate is high (user's definition). | 1.0.6: flash 959,352 B (+2.9 KB). 1.0.7: 963,632 B (+4.3 KB); 341 host checks; lower SRAM margin 360 B. |
| **7. Storage** ✅ (builds 1.0.9 + 1.0.10, device-tested via 1.0.11) | **7a:** `store/polix_store` (portable, host-tested): file = 12-byte header (`PLX`, kind, version, size, FNV-1a) + raw struct; every decoded preset is sanitized (enums / indexes clamped). **When a struct layout changes, bump `kFormatVersion` and add a converter.** Load timing `loadDue()` follows p.108-111 (Instant / Queue Pulses incl. "--" = manual reset / Total Pulses with fallback; loads at once while stopped). `host/polix_storage.cpp`: `/System/Polix/Presets/P<bank><slot>.plx` (written via a temp file), live state in `live0/live1.plx` alternately with a sequence number (newest valid wins at boot), autosave 3 s after the state stops changing; SD work only in `polixUpdate()` (main loop hook in `Tracker.cpp`), the audio tick swaps a read preset in on a pulse and resets. MIDI PC hook in `mtMidi.cpp` (own Polix PC channel). UI: Presets page (function pad row 2 col 12). Load delay / Queue pulses live in GlobalSettings.<br>**7b:** chains in `store` (Chain / ChainLink, quick-chain `chainTap`, `chainLinkPulses` = Total Pulses × repeats with the Queue Pulses fallback, `chainNext` skips empty links; file kind 3, working chain `chain.plx`, slots `Chains/C1-8.plx`). Playback in `polix_storage`: the main loop prefetches the next link's preset; the audio tick counts link pulses and swaps it in exactly on the pulse, applying the link mutes; Stop / Reset / enabling restart at link 1; presets read-only while chaining. UI: Chain page (Shift + PRESETS). User-scale editor `edit/polix_scaleedit` (absolute-note toggles on root-relative masks, copy scale → user slot) and a Scale page with a pad piano (SCALE pad). Not done: Pitch/Switch/Ctrl Load options (the panel is always stored here, so they matter less). | 1.0.9: flash 972,832 B (+9.2 KB). 1.0.10: 980,616 B (+7.8 KB); 389 host checks; lower SRAM margin 360 B. |
| **8. MIDI extras and polish** ✅ (build 1.0.11, device-tested 2026-12-15) | CV→CC and slide CCs were done in Phase 2. New: MX expander in `io/polix_midi_out` (all 9 modes from p.122-124; notes 35-42 / CC 102-109; Transport C ×2/×4 from `Engine::pulseTick()`; Mod Gate value → velocity / CC value), CLK OUT trigger (/1-256 + offset, phase from transport start), MIDI Root channel (factory scales only, p.181), CC learn while stopped (MOD / CV lane edits send their CC once). `mtConfig.polix` layout 3 (+10 items, layouts 1 and 2 migrate). Left out on purpose: MIDI clock / transport / SPP from Polix (the tracker sends them; a second clock would double them, §5.3.1) and SysEx backup (the SD files are the backup). | Flash 984,144 B (+3.5 KB); 398 host checks; lower SRAM margin 360 B. |
| ~~9. Other devices~~ | Out of scope (D2). | |

---

## 7. Open questions / decisions needed

1. ~~Target device~~ → OG Tracker (D2).
2. ~~Coexistence~~ → alongside the sequencer while flash allows, with the strip as fallback (D5).
3. **Sound sources:** MIDI first (D3). Should note tracks also play internal instruments from day one? Should we allow more than 2 note
   tracks that share the panel?
4. ~~AUX inputs~~ → MIDI CC / note / pitch-bend in (D3). Internal LFOs as extra sources: later?
5. ~~OUT A/B~~ → MIDI CC / notes (D3). Internal parameter modulation: stretch goal.
6. ~~Pitch entry~~ → hold pad + jog (D4); the rest of the UI is decided as we go.
7. ~~Naming~~ → tracker-polix (D1). In the docs and UI, describe it as "inspired by Intellijel Metropolix" and don't
   use Intellijel branding.
10. ~~Which converter~~ → generic for now (D7).
11. ~~Coexistence with patterns~~ → the tracker sequencer keeps playing, same clock (D5).
12. ~~Entry point~~ → Shift+Pattern (D8).
13. ~~Preset scope~~ → global (D9).
14. ~~Transport coupling~~ → Play starts both, plus a Polix Run toggle (D11).
8. **Ambiguities in the manual** (§3.3 ratchets, §3.4 accumulator reverse/wrap/default, §2.9 scale count, §3.5 pitch
   order): is real hardware or a Metropolix owner available to check them?
9. **Licence:** confirm that the fork fits Tracker CE Part 2 (no wholesale commercial clone) and does not redistribute
   the proprietary `.psyn` engines differently from upstream.

---

## Sources
* Intellijel Metropolix manual v1.6.5 (2026.08.28): <https://intellijel.com/downloads/manuals/metropolix_manual_v1.6.5_2026.09.16.pdf>
  (all versions: <https://intellijel.com/support>)
* Intellijel firmware updater and changelogs: <https://intellijel.com/firmware/>
* Polyend Tracker CE: <https://github.com/polyend/tracker-ce> (docs/, README, LICENSE)
