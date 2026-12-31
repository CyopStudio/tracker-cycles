#pragma once
// Takes the waveform that the synth screen shows from what one of the synths plays.
#ifdef FEATURE_SYNTH
#include <array>
#include <cstdint>

class SynthScope
{
  public:
    static constexpr int kPoints = 198;

    // ---- main loop
    // -1 = none. Only then the audio interrupt has nothing to do here.
    void watch(int part, bool drums);
    // A new waveform, -127..127 at its loudest. False when there is none since the last call.
    bool take(std::array<int8_t, kPoints>& points);

    // ---- audio and MIDI
    void noteOn(int part, uint8_t note)
    {
        if (part == watched)
        {
            lastNote = note;
        }
    }
    void add(int part, const float* samples, int count)
    {
        if (part == watched && !ready)
        {
            addSamples(samples, count);
        }
    }

  private:
    void addSamples(const float* samples, int count);

    volatile int8_t watched = -1;
    volatile bool ready = false;
    bool drums = false;
    uint8_t lastNote = 60;
    int16_t count = -1; // of points; -1 = waiting for the wave to start
    int16_t waited = 0;
    int16_t step = 1;
    int16_t skip = 0;
    float last = 0;
};

extern SynthScope synthScope;
#endif
