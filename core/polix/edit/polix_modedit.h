// tracker-polix: editing the 8 stages of a MOD lane (manual p.137-145; portable, host-tested).
//
// A stage stores millivolts (-5000..5000, or 0..5000 unipolar) plus a ramp flag, or an on/off
// toggle when the lane drives a gate / trigger destination (or its TYPE is Gate Toggle). The
// value is edited and shown in the destination's units, as on the Metropolix: semitones for
// the pitch destinations, octaves for Octave, whole steps of the parameter for continuous
// destinations (e.g. +2 on Stages Len), volts when there is no destination.
#pragma once
#include <stdint.h>

#include "../engine/polix_preset.h"

namespace polix
{

bool modLaneIsGate(const ModLaneData& lane);

// Jog on a stage: delta detents in the destination's units (coarse = Shift: bigger steps).
void stepModStage(Preset& p, int lane, int stage, int delta, bool coarse);
// Tap: on gate lanes toggles the stage's gate; on others does nothing.
void tapModStage(Preset& p, int lane, int stage);
// Toggles the stage's ramp (continuous lanes).
void toggleModRamp(Preset& p, int lane, int stage);
// Back to 0 V / gate off / no ramp.
void clearModStage(Preset& p, int lane, int stage);

// Short text for a stage value (up to 6 characters), e.g. "+3st", "+2", "On", "-1.5V".
void modStageText(const Preset& p, int lane, int stage, char* out, int cap);
// Pad level 0..3 for a stage's value (magnitude, or the gate).
int modStageLevel(const Preset& p, int lane, int stage);

// "TRK 1" / "TRK 2" / "TRK 1+2" for an assign mask.
const char* assignName(uint8_t assign);

} // namespace polix
