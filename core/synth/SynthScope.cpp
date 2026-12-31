#include "SynthScope.h"

#ifdef FEATURE_SYNTH
#include "cr_section_macros.h"
#include "interruptsControl.h"

#include <algorithm>
#include <cmath>

SynthScope synthScope;

namespace
{
// Filled a few samples at a time by the audio interrupt, which only uses it while the synth screen
// is open. Not in the fast memory, which is almost full.
__NOINIT(EXTERNAL_RAM) float scopePoints[SynthScope::kPoints];
}

void SynthScope::watch(int part, bool isDrums)
{
    DISABLE_AUDIO_INTERRUPTS();
    watched = static_cast<int8_t>(part);
    drums = isDrums;
    lastNote = 60;
    count = -1;
    waited = 0;
    ready = false;
    ENABLE_AUDIO_INTERRUPTS();
}

bool SynthScope::take(std::array<int8_t, kPoints>& points)
{
    if (!ready)
    {
        return false;
    }
    float loudest = 1e-4f;
    for (float x : scopePoints)
    {
        loudest = std::max(loudest, std::fabs(x));
    }
    for (int i = 0; i < kPoints; i++)
    {
        points[i] = static_cast<int8_t>(std::lround(scopePoints[i] / loudest * 127.0f));
    }
    ready = false;
    return true;
}

void SynthScope::addSamples(const float* samples, int sampleCount)
{
    constexpr int kPatience = 3000; // samples to wait for the wave to start
    constexpr float kDrumStart = 0.02f;
    for (int s = 0; s < sampleCount; s++)
    {
        const float x = samples[s];
        if (count < 0)
        {
            const float start = drums ? kDrumStart : 0.0f;
            if ((last <= start && x > start) || ++waited > kPatience)
            {
                // Two and a half waves of the last note, or a tenth of a second of drums.
                const float hz = 440.0f * std::exp2(static_cast<float>(lastNote - 69) / 12.0f);
                const float length = drums ? 4410.0f : 2.5f * 44100.0f / hz;
                step = static_cast<int16_t>(
                  std::clamp(static_cast<int>(length / kPoints + 0.5f), 1, 32));
                count = 0;
                skip = 0;
            }
        }
        last = x;
        if (count < 0 || skip-- > 0)
        {
            continue;
        }
        skip = static_cast<int16_t>(step - 1);
        scopePoints[count++] = x;
        if (count == kPoints)
        {
            count = -1;
            waited = 0;
            ready = true;
            return;
        }
    }
}
#endif
