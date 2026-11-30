# tracker-polix — behaviour transcribed from the Metropolix manual

These rules come from the manual's diagrams (*Metropolix Manual v1.6.5*; page numbers are the printed ones, and the
PDF page is the printed page + 1). Several of these rules only exist in the diagrams, which text extraction loses.
They are the expected values in `core/polix/tests/test_engine.cpp`.
**Assumption** marks behaviour the manual does not settle. Check it against real hardware if we get the chance.

## Time grid
96 ticks per pulse (p.167: "one tick (1/96th of a clock pulse)"). The tracker step is 576 ticks, so one Polix tick
is 6 tracker ticks.

## Gates and ratchets (p.24, 34-35, 77, 82, 94-97, 166-167)
* **SINGLE:** one gate event at pulse 0. Its *note* is the whole stage.
* **MULTI:** a gate event every Pulse Div pulses. Each note is Pulse Div pulses long, *even past the stage end*,
  and gets cut one tick before the stage boundary (p.167 rows 4 and 6).
* **REST:** nothing. **HOLD:** high for the whole stage and tied into the next one.
* **Stretching Off:** gate = gate% of **one pulse**. Ratchets: that pulse is split into x slots, each gated at gate% (p.94).
* **Stretching On:** gate = gate% of the **note** (p.166).
  * **Multiply:** the note is split into x slots, each gated at gate% of the slot (p.95: div 2, r2 → gates every pulse, ½ pulse long).
  * **Pulse:** x slots of 1/x pulse at the note start (p.96: identical for every div and pulse count).
  * **Gated:** slots of 1/x pulse keep firing while the slot's start is inside the stretched gate window
    (p.97: div 4, 50%, r4 → 8 ratchets across the first 2 pulses).
* Gate% ≥ 100 = hold to the note end; tied if the note reaches the stage end.
* Odd ratchet counts (5, 7) use integer slot boundaries `k*span/x`, so they never drift.
* **Assumption:** ratchets on HOLD stages are ignored.

## Accumulator (p.100-102, 126-134)
Example limits +9 / −5:

| Order | Polarity | +1 | +4 |
|---|---|---|---|
| Wrap | Unipolar | 0 1 … 9 0 1 … | 0 4 8 2 6 0 … (mod 10) |
| Wrap | Bipolar | 0 … 9 −5 −4 … | 0 4 8 −3 1 5 9 −2 … (mod 15) |
| Pendulum | Unipolar | 0 … 9 8 … 0 1 … | 0 4 8 6 2 2 6 8 4 0 4 … (reflects off the limits) |
| Pendulum | Bipolar | 0 … 9 8 … −5 −4 … | 0 4 8 6 2 −2 −4 0 … |

* **Hold** clamps at the limit. **Random:** a 50/30/20 drunk walk with step 1…|amount|, wrapped into the range.
  **Assumption:** unipolar Random also wraps; the manual only states this for bipolar.
* The unipolar range is [0, +limit] for a positive amount and [−limit, 0] for a negative one.
* **Timing:** the first trigger after a reset plays the stage pitch. Each later trigger moves first, then plays.
  This reproduces both p.126 (Stage mode: `CDEF|DDEF|EDEF|FDEF`) and p.127 (Track mode: `CDEF|DEFG|EFGA|FGAB`).
* **Accum Reverse** (decided by the user, 2026-11-30): while the gate is high, the *accumulated* offset plays negated
  (+3 degrees → −3). The stored accumulator is untouched, so the pitches come back when the gate drops. Accum Invert is different:
  it flips the sign of the amount added on each new accumulation. CTRL Accum Dir CCW = accumulate + Reverse.
  It is probably playing the accumulation history backwards (see the p.158 graph).

## Play orders (p.71-74)
* Deterministic orders are expanded over the pool positions 0…n−1.
* **Reverse = mirror** (p → n−1−p); this matches every Reverse example in the manual.
* Jump by k: p → (p+k) mod n until it returns to 0, so Jump by 2 and Jump by 4 give shorter cycles (`1 3 5 7`, `1 5`).
* Arp names → (group, advance): Arp 3 Shift −1 = (3, 1), Arp 4 Shift −2 = (4, 1), Arp 4 Shift −1 = (4, 2).
* Diverge with odd n starts at the middle: lo = (n−1)/2.
* Brownian starts at the first stage (the last in Reverse). Random and Quasi Random start on a random stage.
* **Assumption:** the pool is LEN STAGES stages from OFFSET (wrapping past stage 8) minus skipped stages, and orders
  run over that compacted pool.

## LEN / DIV (p.75-78)
* PULSES = N resets after N *played* pulses, even mid-stage (`S1 S2 S2 S2 | …`). Skipped stages don't count.
* A PULSES reset keeps the CLOCK DIV phase.

## Scales (p.62-64)
49 factory scales were checked note by note against the keyboard diagrams: 35 scales and 14 chords, in the manual's bank order
(`core/polix/engine/polix_scale.cpp`). "Altered" (harmonic minor family) is 0 1 3 4 6 8 9; "Super Locrian" (melodic minor family) is
0 1 3 4 6 8 10. User scales store their own root.

## Pitch pipeline
slider → degree above the Bottom Pitch (quantized up, p.49) → or PITCH override → + accumulator degrees → + Pitch Pre
(semitones, re-quantized to the nearest note, ties go up) → + Transpose + Octave×12 + Pitch Post → + Pitch Offset (fractional).
The slider spans `notesPerOctave × Slider Octaves` steps.

## Engine assumptions (not settled by the manual)
* **Swing:** the second pulse of each pair is delayed by (swing − 50) × 2 % of a track pulse (so 75 % delays it by half a pulse).
  Gates inside the pair are stretched or squeezed in proportion.
* **Slide curves** (the manual gives no times):
  * Analog: up to 0.25 s per semitone at 100, as a constant rate.
  * Tempo: up to 1 beat at 100.
  * Acid: up to 0.5 s at 100, as a constant time.
  * All three use a quadratic response, except Tempo, which is linear.
* **MOD lanes:** every lane stage lasts one lane pulse (CLOCK DIV applies; panel pulse counts do not).
* **Accum Pulse trigger** counts gate events, so a MULTI stage with Pulse Div 2 accumulates once per 2-pulse gate.
* **Accum Track mode:** only stages with a non-zero amount move the shared counter.
* **Root modulation** with Bottom Pitch = ROOT moves the slider bottom too, which transposes the output.
* **Order / Direction changes while playing** continue from the current stage (a Direction flip walks back). A reset restarts the order.
* **Gate Scale** never makes a gate shorter than 1 %.
* **Defaults:** Slider Octaves 2, LIM limits ±7.
