// tracker-polix engine: gate pattern of one stage (gate types, Pulse Count Div, gate length,
// Gate Stretching and the three ratchet modes).
//
// Rules transcribed from the manual's diagrams (p.94-97) and text (p.34-35, 77, 82, 166-167):
//  * A stage lasts pulseCount pulses (96 ticks each).
//  * Gate events: SINGLE fires once, at pulse 0, with a note length of the whole stage.
//    MULTI fires every pulseDiv pulses; each note lasts pulseDiv pulses (a stretched gate that
//    runs past the stage end is cut one tick before the boundary, p.167).
//    REST fires nothing. HOLD is high for the whole stage and tied into the next stage.
//  * Stretching Off: gate length = gate% of one pulse. Ratchets split that one pulse into x
//    equal slots, each gated at gate% of the slot.
//  * Stretching On: gate length = gate% of the note.
//      Multiply: the note is split into x slots, each gated at gate% of the slot.
//      Pulse:    x slots of 1/x pulse at the note's start (classic ratchet).
//      Gated:    slots of 1/x pulse keep firing while their start is inside the stretched gate.
//  * gate% >= 100 means "hold": the gate stays high to the end of its note.
//  * Gates end one tick before the stage boundary unless they are tied (p.167).
// Not covered yet (no information in the manual): ratchets on HOLD stages (ignored here).
#pragma once
#include "polix_types.h"

namespace polix
{

struct GateParams
{
    GateType type = GateType::Multi;
    uint8_t pulseCount = 1;  // 1..8
    uint8_t pulseDiv = 1;    // 1..8 (MULTI only)
    uint8_t gatePercent = 50; // 1..99, 100 = hold (after Gate Scale has been applied)
    bool stretch = false;
    RatchetMode ratchetMode = RatchetMode::Multiply;
    uint8_t ratchets = 1; // 1..8
};

struct Gate
{
    uint16_t start;   // ticks from the stage start
    uint16_t end;     // exclusive
    uint8_t pulse;    // pulse index (0-based) the gate event belongs to (for per-pulse probability)
    uint8_t ratchet;  // ratchet index within the event
    bool tied;        // stays high into the next stage (HOLD / 100% at the stage end)
};

// Worst case: MULTI, 8 pulses, div 1, 8 ratchets, Gated on a stretched note = 64 gates.
static constexpr int kMaxStageGates = kMaxPulseCount * kMaxRatchets;

// Fills out[] in time order and returns the number of gates.
int computeStageGates(const GateParams& p, Gate* out);

} // namespace polix
