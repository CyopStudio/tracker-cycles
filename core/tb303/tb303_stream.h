#pragma once

// The TB303 in the audio graph, with the same outputs as the PolySynth of the other Trackers.
#ifdef FEATURE_TB303

#include "AudioStream.h"
#include "tb303_part.h"

class Synth;

class Tb303Stream : public AudioStream
{
  public:
    Tb303Stream()
      : AudioStream(0, nullptr)
    {
    }

    void init(Synth*); // the first of all calls: sets up the synth itself
    void setGain(int, float gainDb) { gain = tb303::dbToAmplitude(gainDb); }
    void update() override;

    static constexpr int kRightChannelOffset = kSynthParts;
    static constexpr int kSend1Offset = 2 * kSynthParts;
    static constexpr int kSend2Offset = 3 * kSynthParts;

  private:
    float gain = 0.0f;
    bool ready = false;
};

#endif
