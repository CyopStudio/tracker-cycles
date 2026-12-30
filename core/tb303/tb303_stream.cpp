#ifdef FEATURE_TB303

#include "tb303_stream.h"

#include "tb303_synth.h"

#include <algorithm>
#include <cstring>

namespace
{

// Bends over from about half of full scale and never wraps.
inline int16_t toSample(float x)
{
    x = std::clamp(x, -1.5f, 1.5f);
    return static_cast<int16_t>((x - (4.0f / 27.0f) * x * x * x) * 32767.0f);
}

} // namespace

void Tb303Stream::init(Synth*)
{
    tb303Init();
    ready = true;
}

void Tb303Stream::update()
{
    if (!ready)
    {
        return;
    }
    tb303::Part& part = tb303Part();
    const bool sounds = part.active();
    if (!sounds && !AudioStream::renderMode)
    {
        return; // no block is silence
    }
    audio_block_t* before = allocate(); // for the sends, which have their own levels
    if (before == nullptr)
    {
        return;
    }
    if (!sounds)
    {
        // An export writes what arrives, so it needs the silence too.
        memset(before->data, 0, sizeof(before->data));
        for (int output = 0; output < 4; output++)
        {
            transmit(before, output);
        }
        release(before);
        return;
    }
    audio_block_t* after = allocate();
    if (after == nullptr)
    {
        release(before);
        return;
    }

    static float buffer[AUDIO_BLOCK_SAMPLES];
    part.render(buffer, AUDIO_BLOCK_SAMPLES);
    tb303Scope(buffer, AUDIO_BLOCK_SAMPLES);
    for (int i = 0; i < AUDIO_BLOCK_SAMPLES; i++)
    {
        before->data[i] = toSample(buffer[i]);
        after->data[i] = toSample(buffer[i] * gain);
    }
    transmit(after, 0);
    transmit(after, kRightChannelOffset);
    transmit(before, kSend1Offset);
    transmit(before, kSend2Offset);
    release(before);
    release(after);
}

#endif
