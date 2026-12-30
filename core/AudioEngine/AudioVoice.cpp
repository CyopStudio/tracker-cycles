#include "AudioVoice.h"

#ifndef PLATFORM_IMX
AudioVoice::AudioVoice()
  : playerSum(filter, amplifier, sideSum, monoToStereo)
{
    connections.push_back(new AudioConnection(&memoryPlayer, 0, &playerSum, 0));
    for (int k = 1; k < kPlayers; k++)
        connections.push_back(new AudioConnection(&extraPlayers[k - 1], 0, &playerSum, k));
    for (int side = 0; side < kSides; side++)
    {
        connections.push_back(new AudioConnection(&playerSum, side, &bitDepth[side], 0));
        connections.push_back(new AudioConnection(&bitDepth[side], &filter[side]));
        connections.push_back(new AudioConnection(&filter[side], &amplifier[side]));
        connections.push_back(new AudioConnection(&filter[side], 0, &sideSum[0], side));
        connections.push_back(new AudioConnection(&amplifier[side], 0, &monoToStereo, side));
        connections.push_back(new AudioConnection(&amplifier[side], 0, &sideSum[1], side));
    }
    connections.push_back(new AudioConnection(&sideSum[1], &rms));
}
#else
AudioVoice::AudioVoice()
{
    for (int channel = 0; channel < VoiceChannels::kChannelsCount; channel++)
    {
        connections.push_back(new AudioConnection(&memoryPlayer[channel], &bitDepth[channel]));
        connections.push_back(new AudioConnection(&bitDepth[channel], &filter[channel]));
        connections.push_back(new AudioConnection(&filter[channel], &amplifier[channel]));
        connections.push_back(new AudioConnection(&amplifier[channel], &panningAmplifier[channel]));
        connections.push_back(new AudioConnection(&amplifier[channel], &rms[channel]));
    }
}
#endif

#ifndef PLATFORM_IMX
AudioPlayMemory* AudioVoice::getMemoryPlayer()
{
    return &memoryPlayer;
}
#else
AudioPlayMemory* AudioVoice::getMemoryPlayer(VoiceChannels channel)
{
    return &memoryPlayer[channel];
}
#endif

#ifndef PLATFORM_IMX
AudioBitDepth* AudioVoice::getBitDepth(int side)
{
    return &bitDepth[side];
}
#else
AudioBitDepth* AudioVoice::getBitDepth(VoiceChannels channel)
{
    return &bitDepth[channel];
}
#endif

#ifndef PLATFORM_IMX
AudioFilterStateVariable* AudioVoice::getFilter(int side)
{
    return &filter[side];
}
#else
AudioFilterStateVariable* AudioVoice::getFilter(VoiceChannels channel)
{
    return &filter[channel];
}
#endif

#ifndef PLATFORM_IMX
AudioAmplifier* AudioVoice::getAmplifier(int side)
{
    return &amplifier[side];
}
#else
AudioAmplifier* AudioVoice::getAmplifier(VoiceChannels channel)
{
    return &amplifier[channel];
}
#endif

#ifndef PLATFORM_IMX
MonoToStereo* AudioVoice::getMonoToStereo()
{
    return &monoToStereo;
}
#else
AudioAmplifier* AudioVoice::getPanningAmplifier(VoiceChannels channel)
{
    return &panningAmplifier[channel];
}
#endif

#ifndef PLATFORM_IMX
AudioAnalyzeRMS* AudioVoice::getRMS()
{
    return &rms;
}
#else
AudioAnalyzeRMS* AudioVoice::getRMS(VoiceChannels channel)
{
    return &rms[channel];
}
#endif

envelopeGenerator* AudioVoice::getEnvelopeGenerator(EnvelopeGeneratorType type)
{
    return &envelope[type];
}
