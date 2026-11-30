#include "polix_pitch.h"

#include <math.h>

namespace polix
{

int stageBasePitch(const PitchInput& in, const PitchSettings& s)
{
    int pitch;
    if (in.pitchOverride != kNoPitchOverride)
    {
        pitch = quantizeUp(s.scale, in.pitchOverride);
    }
    else
    {
        int pos = in.slider < 0 ? 0 : (in.slider > kSliderMax ? kSliderMax : in.slider);
        if (s.sliderInverted)
            pos = kSliderMax - pos;
        const int octaves = s.sliderOctaves < 1 ? 1 : (s.sliderOctaves > 4 ? 4 : s.sliderOctaves);
        const int steps = notesPerOctave(s.scale) * octaves; // the slider spans steps + 1 notes
        const int degree = (pos * steps + kSliderMax / 2) / kSliderMax;
        pitch = stepDegrees(s.scale, quantizeUp(s.scale, s.bottomPitch), degree);
    }
    return stepDegrees(s.scale, pitch, in.accumDegrees);
}

float outputPitch(const PitchInput& in, const PitchSettings& s, const PitchMods& mods)
{
    int pitch = stageBasePitch(in, s);
    if (mods.preSemis != 0.0f)
        pitch = quantizeNearest(s.scale, static_cast<float>(pitch) + mods.preSemis);
    pitch += s.transpose + mods.octave * 12 + mods.postSemis;
    return static_cast<float>(pitch) + mods.offsetSemis;
}

float slideSeconds(SlideType type, int amount, float intervalSemis, float pulseSeconds)
{
    if (amount <= 0)
        return 0.0f;
    const float a = (amount > 100 ? 100 : amount) / 100.0f;
    switch (type)
    {
        case SlideType::Analog: // constant rate: up to 0.25 s per semitone at 100
            return fabsf(intervalSemis) * a * a * 0.25f;
        case SlideType::Tempo: // up to one beat (4 pulses) at 100, whatever the interval
            return a * 4.0f * pulseSeconds;
        case SlideType::Acid: // constant time: up to 0.5 s at 100
            return a * a * 0.5f;
    }
    return 0.0f;
}

} // namespace polix
