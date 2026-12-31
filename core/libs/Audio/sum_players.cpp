#include "sum_players.h"

AUDIO_CORE_RAM void AudioSideSum::update(void)
{
    audio_block_t* right = receiveReadOnly(1);
    audio_block_t* left = right ? receiveWritable(0) : receiveReadOnly(0);
    if (left)
    {
        if (right)
        {
            for (int k = 0; k < AUDIO_BLOCK_SAMPLES; k++)
                left->data[k] = (int16_t)signed_saturate_rshift(
                  ((int32_t)left->data[k] + right->data[k]) * level_, 16, 14);
        }
        transmit(left);
        release(left);
    }
    if (right)
        release(right);
}
