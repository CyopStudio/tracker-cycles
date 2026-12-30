#ifndef AUDIOENGINE_SYNTHVOICE_H_
#define AUDIOENGINE_SYNTHVOICE_H_
#ifdef HAS_SYNTH_PARTS
#include "amplifier.h"
#include "monoToStereo.h"
#ifdef FEATURE_TB303
#include "../tb303/tb303_stream.h"
#else
#include "synth_PolySynth.h"
#endif
#include <vector>

class Synth;

#ifdef FEATURE_TB303
using SynthSource = Tb303Stream; // the same outputs, for one part
#else
using SynthSource = PolySynth;
#endif

class SynthVoice
{
  public:
    static constexpr int kSend1ChannelOffset = SynthSource::kSend1Offset;
    static constexpr int kSend2ChannelOffset = SynthSource::kSend2Offset;
    static constexpr int kPostFaderLeftChannelOffset = 0;
    static constexpr int kPostFaderRightChannelOffset = SynthSource::kRightChannelOffset;
    static constexpr int kMacroCCIdxStart = 102;

    enum Channels
    {
        kLeft,
        kRight,

        kChannelsCount
    };

    SynthVoice();
    void init(Synth* synth);
    SynthSource* getPolySynth();
    AudioAmplifier* getPanningAmplifier(int synthIdx, Channels channel);

  private:
#ifdef FEATURE_TB303
    SynthSource polySynth; // runs before the amplifiers
#endif
    AudioAmplifier panningAmplifier[kSynthParts][Channels::kChannelsCount];
#ifndef FEATURE_TB303
    SynthSource polySynth;
#endif
};

#endif
#endif /* AUDIOENGINE_SYNTHVOICE_H_ */
