// Tracker Cycles: sums a track's sample players (polyphony, docs/tidal_voices.md)
// into the track's crusher / filter / amp chain, with a volume and a pan per
// player. No input -> no output (silence, the AudioStream convention); one
// input at unity gain -> passed through untouched; otherwise sum of input x
// gain, saturated. Players with different pans: output 0 is the left mix and
// output 1 the right one, each with a chain of its own (player_pan.h).
#pragma once

#include "AudioStream.h"
#include "amplifier.h"
#include "filter_variable.h"
#include "monoToStereo.h"
#include "player_pan.h"
#include "utility/dspinst.h"

// The track's signal before its pan, for what takes it in mono (the sends, the
// level meter, the limiter's sidechain); of a split track, both sides.
class AudioSideSum : public AudioStream
{
  public:
    AudioSideSum()
      : AudioStream(2, inputQueueArray)
    {
    }
    void level(int32_t q14) { level_ = q14; }
    virtual void update(void);

  private:
    int32_t level_ = 1 << 14;
    audio_block_t* inputQueueArray[2];
};

template<int N>
class AudioSumPlayers : public AudioStream
{
  public:
    AudioSumPlayers(AudioFilterStateVariable* filter,
                    AudioAmplifier* amp,
                    AudioSideSum* sideSum,
                    MonoToStereo& out)
      : AudioStream(N, inputQueueArray)
      , filter_(filter)
      , amp_(amp)
      , sideSum_(sideSum)
      , out_(out)
    {
    }

    // volume of input i's new note (0..~16); takes effect from the next block
    void gain(int i, float g)
    {
        if (i < 0 || i >= N)
            return;
        // the volume curve's top is ~15.8
        pan_.volume(i, (int32_t)(clamp<float>(g, 0.0f, 16.0f) * pan_.kUnity));
    }
    void pan(int i, float left, float right)  // 0..1
    {
        pan_.pan(i, (int32_t)(left * pan_.kUnity), (int32_t)(right * pan_.kUnity));
    }

    virtual void update(void)
    {
        audio_block_t* in[N];
        uint32_t present = 0;
        int last = -1;
        for (int i = 0; i < N; i++)
        {
            in[i] = receiveReadOnly(i);
            if (in[i])
            {
                present |= 1u << i;
                last = i;
            }
        }
        if (!present)
        {
            pan_.silent();
            return;
        }
        const auto change = pan_.plan(present);
        if (change == pan_.kSplit)
        {
            // each side's filter goes on from its share of the mono one
            filter_[1].continueFrom(filter_[0], pan_.track(1));
            filter_[0].continueFrom(filter_[0], pan_.track(0));
            amp_[1].continueFrom(amp_[0]);
        }
        else if (change == pan_.kJoin && pan_.track(0) != pan_.kUnity)
        {
            filter_[0].continueFrom(filter_[1], pan_.kUnity);  // the side that has all of it
        }
        const bool split = pan_.split();
        out_.pan(split ? pan_.kUnity : pan_.track(0), split ? pan_.kUnity : pan_.track(1), pan_.snap());
        sideSum_[0].level(pan_.send());
        sideSum_[1].level(pan_.send());

        if (!split && present == (1u << last) && pan_.volume(last) == pan_.kUnity)
        {
            transmit(in[last]);
        }
        else
        {
            for (int side = 0; side < (split ? 2 : 1); side++)
                mix(in, side);
        }
        for (int i = 0; i < N; i++)
        {
            if (in[i])
            {
                pan_.settle(i);
                release(in[i]);
            }
        }
    }

  private:
    void mix(audio_block_t* const* in, int side)
    {
        audio_block_t* out = allocate();
        if (!out)
            return;
        int32_t acc[AUDIO_BLOCK_SAMPLES] = {};
        for (int i = 0; i < N; i++)
        {
            if (!in[i])
                continue;
            int32_t g, step;
            pan_.ramp(i, side, AUDIO_BLOCK_SAMPLES, g, step);
            if (!g && !step)
                continue;
            const uint32_t* s = (const uint32_t*)in[i]->data;
            for (int k = 0; k < AUDIO_BLOCK_SAMPLES; k += 2)
            {
                const uint32_t v = *s++;
                acc[k] += signed_multiply_32x16b(g, v);
                g += step;
                acc[k + 1] += signed_multiply_32x16t(g, v);
                g += step;
            }
        }
        for (int k = 0; k < AUDIO_BLOCK_SAMPLES; k++)
            out->data[k] = (int16_t)signed_saturate_rshift(acc[k], 16, 0);
        transmit(out, side);
        release(out);
    }

    PlayerPan<N> pan_;
    AudioFilterStateVariable* filter_;  // [2]: left (or mono), right
    AudioAmplifier* amp_;               // [2]
    AudioSideSum* sideSum_;             // [2]: after the filters, after the amps
    MonoToStereo& out_;
    audio_block_t* inputQueueArray[N];
};
