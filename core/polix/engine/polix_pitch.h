// tracker-polix engine: pitch pipeline and slide timing (manual p.21-22, 34, 49, 80-81, 89-90,
// 151, 160-162).
//
// Order (inferred from the manual; see TRACKER_POLIX_PLAN.md §3.5):
//   slider position (0..kSliderMax) -> Slider Dir / Slider Invert -> Slider Octaves (1..4)
//     -> scale degree above the Bottom Pitch (first in-scale note at or above it)
//   or PITCH override (an absolute note; re-quantized upward if the scale changed)
//   + accumulator (scale degrees)
//   + Pitch Pre (semitones, 1V/oct, before the quantizer) -> nearest in-scale note
//   + Transpose (+-60 st) + Octave * 12 + Pitch Post (whole semitones)
//   + Pitch Offset (fractional semitones, never quantized)
// The result is semitones above C0 (0 V). The output layer turns it into note + pitch bend.
#pragma once
#include "polix_scale.h"
#include "polix_types.h"

namespace polix
{

static constexpr int kSliderMax = 1023; // slider positions are stored as 0..1023
static constexpr int kNoPitchOverride = -1;

struct PitchInput
{
    int slider = 0;                    // 0..kSliderMax
    int pitchOverride = kNoPitchOverride; // semitones above C0 (C0..C5 = 0..60) or -1
    int accumDegrees = 0;
};

struct PitchSettings
{
    ScaleRef scale;
    int bottomPitch = 0;  // semitones above C0 of the slider's bottom (before quantizing up)
    int sliderOctaves = 2; // 1..4 (default: assumption)
    bool sliderInverted = false;
    int transpose = 0;     // -60..+60
};

struct PitchMods
{
    float preSemis = 0.0f;    // Pitch Pre, before the quantizer
    int octave = 0;           // Octave
    int postSemis = 0;        // Pitch Post (whole semitones)
    float offsetSemis = 0.0f; // Pitch Offset (unquantized)
};

// The quantized stage pitch before transpose / post / offset (useful for the Note Overview).
int stageBasePitch(const PitchInput& in, const PitchSettings& s);
// The full output pitch in semitones above C0.
float outputPitch(const PitchInput& in, const PitchSettings& s, const PitchMods& mods);

// Glide time in seconds for a pitch change of `interval` semitones (0 = jump).
// Analog: constant rate; Tempo: a fraction of a beat, any interval; Acid: constant time.
// The curves are assumptions (the manual gives no times), see docs/polix_test_vectors.md.
float slideSeconds(SlideType type, int amount, float intervalSemis, float pulseSeconds);

} // namespace polix
